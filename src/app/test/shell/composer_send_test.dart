/// Focused composer send-behavior tests (issue #31) for `_ComposerBar` and
/// `_SendButton` in `lib/shell/gcs_shell.dart`.
///
/// Harness copied from `test/chat_shell_test.dart` (injected cubits, no FFI,
/// recording transport; cubits built inside each test body so `tester.pump`
/// flushes their async broadcast streams). Focus: the input handoffs around
/// sending — typed tap, keyboard send action, hardware Enter, room switching,
/// empty/whitespace/no-room/no-ready guards, accessible name and disabled
/// state, transport rejection feedback, and the narrow phone layout with a
/// keyboard inset.
///
/// The trailing `composer screenshots` group is skipped unless
/// `COMPOSER_SHOTS_DIR` is set; it renders the REAL shell (rail + flow +
/// composer) at each PR shot size and writes whole-window PNGs, with real
/// SDK fonts (Roboto + MaterialIcons) loaded for that group only.
library;

import 'dart:io' show Directory, File, Platform;
import 'dart:typed_data' show ByteData, Uint8List;
import 'dart:ui' as ui show Image, ImageByteFormat, Tristate;

import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart' show RenderRepaintBoundary;
import 'package:flutter/semantics.dart' show SemanticsData;
import 'package:flutter/services.dart' show FontLoader, LogicalKeyboardKey;
import 'package:flutter_test/flutter_test.dart';

import 'package:flutter_app/cubits/composer_cubit.dart';
import 'package:flutter_app/cubits/message_flow_cubit.dart';
import 'package:flutter_app/cubits/rail_cubit.dart';
import 'package:flutter_app/cubits/session_cubit.dart';
import 'package:flutter_app/generated/chat/chat_message_flow.dart'
    show ChatFlowItemTextBubble;
import 'package:flutter_app/generated/proto/gcs_chat.pb.dart';
import 'package:flutter_app/shell/gcs_shell.dart';
import 'package:flutter_app/theme/gcs_theme.dart';
import 'package:frontend_scaffold/components/scaffold_composer.dart';

/// Inert [SessionCubit] the test can flip to ready (no bindings = no FFI).
class _ReadyableSessionCubit extends SessionCubit {
  /// Creates an inert session cubit with dispatch targets wired.
  _ReadyableSessionCubit({super.railCubit, super.messageFlowCubit});

  /// Forces the readiness flag the C++ side normally pushes.
  void setReady(bool ready) {
    emit(state.copyWith(isReady: ready));
  }
}

/// Transport double capturing published command envelopes (D-27 seam).
/// Flipping [accept] to false makes every publish refuse (D-07 rejection).
class _RecordingTransport implements GcsCommandTransport {
  final List<GcsCommand> commands = <GcsCommand>[];

  /// Whether `publishCommand` accepts (false = transport rejection).
  bool accept = true;

  @override
  bool publishCommand(GcsCommand command) {
    commands.add(command);
    return accept;
  }
}

/// Wait-condition template (never a sleep): pumps 16ms fake-clock frames
/// until [condition] holds, bounded by [maxFrames]. Covers the chained
/// async stream hops (cubits emit through an async broadcast controller).
Future<void> _pumpUntil(
  WidgetTester tester,
  bool Function() condition, {
  int maxFrames = 20,
}) async {
  for (int i = 0; i < maxFrames && !condition(); i++) {
    await tester.pump(const Duration(milliseconds: 16));
  }
}

/// Seeds the rail with one space ('ops') holding the named rooms as its
/// children, then marks every room joined via the RoomList path.
void _seedJoinedRooms(RailCubit rail, List<String> roomNames) {
  rail.setTree(
    <SpaceRecord>[
      SpaceRecord()
        ..id = 'space-1'
        ..name = 'ops',
    ],
    <RoomRecord>[
      for (final String name in roomNames)
        RoomRecord()
          ..id = name
          ..name = name
          ..parentSpaceId = 'space-1',
    ],
  );
  rail.setRooms(<String>[
    for (final String name in roomNames) 'gcs/chat/$name',
  ]);
}

/// The one composer text field of the shell (no dialogs are open here).
Finder get _composerField => find.byType(TextField);

/// Pumped shell plus the injected cubits/transport, built inside the test
/// body's zone (see `test/chat_shell_test.dart` for why `setUp` is wrong).
class _ComposerHarness {
  _ComposerHarness._(
    this.rail,
    this.flow,
    this.session,
    this.composer,
    this.transport,
  );

  /// Pumps the real [GCSChat] with every cubit injected (no FFI).
  /// [hideDebugBanner] turns off the MaterialApp debug ribbon (capture group
  /// only — the always-on tests keep the default banner).
  static Future<_ComposerHarness> pump(
    WidgetTester tester, {
    _RecordingTransport? transport,
    GlobalKey? boundaryKey,
    bool hideDebugBanner = false,
  }) async {
    final RailCubit rail = RailCubit();
    final MessageFlowCubit flow = MessageFlowCubit();
    final _ReadyableSessionCubit session = _ReadyableSessionCubit(
      railCubit: rail,
      messageFlowCubit: flow,
    );
    final _RecordingTransport effectiveTransport =
        transport ?? _RecordingTransport();
    final ComposerCubit composer = ComposerCubit(
      transport: effectiveTransport,
      railCubit: rail,
    );
    addTearDown(composer.close);
    addTearDown(session.close);
    addTearDown(flow.close);
    addTearDown(rail.close);

    final GCSChat shell = GCSChat(
      sessionCubit: session,
      railCubit: rail,
      messageFlowCubit: flow,
      composerCubit: composer,
    );
    // With a capture key the boundary wraps the WHOLE MaterialApp (not the
    // home): toasts live in the Navigator overlay, an ancestor of `home`, so
    // a home-level boundary would crop them out of the send-failed shot.
    await tester.pumpWidget(
      boundaryKey == null
          ? MaterialApp(
              theme: GcsTheme.light,
              debugShowCheckedModeBanner: !hideDebugBanner,
              home: shell,
            )
          : RepaintBoundary(
              key: boundaryKey,
              child: MaterialApp(
                theme: GcsTheme.light,
                debugShowCheckedModeBanner: !hideDebugBanner,
                home: shell,
              ),
            ),
    );
    return _ComposerHarness._(
      rail,
      flow,
      session,
      composer,
      effectiveTransport,
    );
  }

  final RailCubit rail;
  final MessageFlowCubit flow;
  final _ReadyableSessionCubit session;
  final ComposerCubit composer;
  final _RecordingTransport transport;

  /// Taps [room]'s rail row when the rail is on screen; drives
  /// [RailCubit.selectRoom] directly when it is not (mobile layout keeps the
  /// rail inside a closed drawer).
  Future<void> selectRoom(WidgetTester tester, String room) async {
    if (find.text(room).evaluate().isNotEmpty) {
      await tester.tap(find.text(room));
    } else {
      rail.selectRoom('gcs/chat/$room');
      await tester.pump();
    }
  }

  /// Selects [room] in the rail and flips the session ready, waiting for both
  /// projections (composer active room, enabled text field), via [selectRoom].
  Future<void> selectRoomAndReady(WidgetTester tester, String room) async {
    await selectRoom(tester, room);
    await _pumpUntil(
      tester,
      () => composer.state.activeRoom == 'gcs/chat/$room',
    );
    session.setReady(true);
    await _pumpUntil(
      tester,
      () => tester.widget<TextField>(_composerField).enabled == true,
    );
  }
}

void main() {
  testWidgets(
    'typed tap send publishes exactly one send_text to the selected room and clears the field',
    (WidgetTester tester) async {
      final _ComposerHarness h = await _ComposerHarness.pump(tester);
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoomAndReady(tester, 'smoke-test');

      await tester.enterText(_composerField, 'hello from the tap');
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();

      expect(h.transport.commands, hasLength(1));
      final GcsCommand command = h.transport.commands.single;
      expect(command.whichPayload(), GcsCommand_Payload.sendText);
      expect(command.sendText.roomTopic, 'gcs/chat/smoke-test');
      expect(command.sendText.text, 'hello from the tap');
      // The atom-owned field controller cleared after the submit, and the
      // cubit dropped the published draft.
      expect(
        tester.widget<TextField>(_composerField).controller!.text,
        isEmpty,
      );
      expect(h.composer.state.draft, isEmpty);
    },
  );

  testWidgets(
    'keyboard send action publishes once; hardware Enter is not a submit; one tap never double-publishes',
    (WidgetTester tester) async {
      final _ComposerHarness h = await _ComposerHarness.pump(tester);
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoomAndReady(tester, 'smoke-test');

      // Keyboard send action on the focused field.
      await tester.enterText(_composerField, 'hello from the keyboard');
      await tester.testTextInput.receiveAction(TextInputAction.send);
      await tester.pump();

      expect(h.transport.commands, hasLength(1));
      expect(
        h.transport.commands.single.whichPayload(),
        GcsCommand_Payload.sendText,
      );
      expect(
        h.transport.commands.single.sendText.roomTopic,
        'gcs/chat/smoke-test',
      );
      expect(
        h.transport.commands.single.sendText.text,
        'hello from the keyboard',
      );

      // Hardware Enter on the still-focused field: the single-line composer
      // atom has no hardware-Enter submit, so nothing extra may publish.
      await tester.enterText(_composerField, 'typed after enter probe');
      await tester.sendKeyEvent(LogicalKeyboardKey.enter);
      await tester.pump();
      expect(h.transport.commands, hasLength(1));

      // A single tap publishes exactly one more command — never two.
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();
      expect(h.transport.commands, hasLength(2));
      expect(
        h.transport.commands.last.sendText.text,
        'typed after enter probe',
      );
      expect(
        h.transport.commands.last.sendText.roomTopic,
        'gcs/chat/smoke-test',
      );
    },
  );

  testWidgets('switching rooms routes each send to its own room', (
    WidgetTester tester,
  ) async {
    final _ComposerHarness h = await _ComposerHarness.pump(tester);
    _seedJoinedRooms(h.rail, <String>['room-a', 'room-b']);
    await tester.pump();
    await h.selectRoomAndReady(tester, 'room-a');

    await tester.enterText(_composerField, 'to room a');
    await tester.tap(find.byIcon(Icons.send));
    await tester.pump();
    expect(h.transport.commands, hasLength(1));

    await h.selectRoom(tester, 'room-b');
    await _pumpUntil(
      tester,
      () => h.composer.state.activeRoom == 'gcs/chat/room-b',
    );
    await tester.enterText(_composerField, 'to room b');
    await tester.tap(find.byIcon(Icons.send));
    await tester.pump();

    expect(h.transport.commands, hasLength(2));
    expect(h.transport.commands[0].sendText.roomTopic, 'gcs/chat/room-a');
    expect(h.transport.commands[0].sendText.text, 'to room a');
    expect(h.transport.commands[1].sendText.roomTopic, 'gcs/chat/room-b');
    expect(h.transport.commands[1].sendText.text, 'to room b');
  });

  testWidgets(
    'empty and whitespace drafts publish nothing from tap or keyboard',
    (WidgetTester tester) async {
      final _ComposerHarness h = await _ComposerHarness.pump(tester);
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoomAndReady(tester, 'smoke-test');

      // Empty draft, keyboard send action.
      await tester.enterText(_composerField, '');
      await tester.testTextInput.receiveAction(TextInputAction.send);
      await tester.pump();
      expect(h.transport.commands, isEmpty);

      // Empty draft, send-icon tap.
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();
      expect(h.transport.commands, isEmpty);

      // Whitespace-only draft, keyboard send action.
      await tester.enterText(_composerField, '   ');
      await tester.testTextInput.receiveAction(TextInputAction.send);
      await tester.pump();
      expect(h.transport.commands, isEmpty);

      // Whitespace-only draft, send-icon tap.
      await tester.enterText(_composerField, ' \t ');
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();
      expect(h.transport.commands, isEmpty);

      expect(h.composer.state.isSendable, isFalse);
    },
  );

  testWidgets('no room selected with a ready session publishes nothing', (
    WidgetTester tester,
  ) async {
    final _ComposerHarness h = await _ComposerHarness.pump(tester);
    _seedJoinedRooms(h.rail, <String>['smoke-test']);
    await tester.pump();
    // Room exists and is joined, but nothing is selected.
    h.session.setReady(true);
    await _pumpUntil(
      tester,
      () => tester.widget<TextField>(_composerField).enabled == true,
    );
    expect(h.composer.state.activeRoom, isNull);

    await tester.enterText(_composerField, 'never lands');
    await tester.tap(find.byIcon(Icons.send));
    await tester.pump();
    await tester.testTextInput.receiveAction(TextInputAction.send);
    await tester.pump();

    expect(h.transport.commands, isEmpty);
  });

  testWidgets(
    'disabled state: field disabled, no publish, semantics node reports disabled',
    (WidgetTester tester) async {
      final _ComposerHarness h = await _ComposerHarness.pump(tester);
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoom(tester, 'smoke-test');
      await _pumpUntil(tester, () => h.composer.state.activeRoom != null);
      // Session NOT ready.

      TextField textField() => tester.widget<TextField>(_composerField);
      expect(textField().enabled, isFalse, reason: 'not ready -> disabled');

      await tester.enterText(_composerField, 'blocked by readiness');
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();
      expect(h.transport.commands, isEmpty);

      final SemanticsHandle semantics = tester.ensureSemantics();
      final SemanticsData disabled = tester
          .getSemantics(find.bySemanticsLabel('Send message'))
          .getSemanticsData();
      expect(disabled.label, 'Send message');
      expect(disabled.flagsCollection.isButton, isTrue);
      expect(disabled.flagsCollection.isEnabled, ui.Tristate.isFalse);

      // Flipping readiness enables the same node (label and role unchanged).
      h.session.setReady(true);
      await _pumpUntil(tester, () => textField().enabled == true);
      final SemanticsData enabled = tester
          .getSemantics(find.bySemanticsLabel('Send message'))
          .getSemanticsData();
      expect(enabled.label, 'Send message');
      expect(enabled.flagsCollection.isButton, isTrue);
      expect(enabled.flagsCollection.isEnabled, ui.Tristate.isTrue);
      semantics.dispose();
    },
  );

  testWidgets(
    'transport rejection: one attempt per action, visible toast, draft kept for a manual re-send',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport()
        ..accept = false;
      final _ComposerHarness h = await _ComposerHarness.pump(
        tester,
        transport: transport,
      );
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoomAndReady(tester, 'smoke-test');

      await tester.enterText(_composerField, 'will fail once');
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();

      // Exactly one attempt for the one user action, and a visible toast.
      expect(h.transport.commands, hasLength(1));
      await _pumpUntil(
        tester,
        () => find.text(kSendFailedToastTitle).evaluate().isNotEmpty,
      );
      expect(find.text(kSendFailedToastMessage), findsOneWidget);

      // No silent resend while frames keep pumping.
      for (int i = 0; i < 5; i++) {
        await tester.pump(const Duration(milliseconds: 100));
      }
      expect(h.transport.commands, hasLength(1));

      // The failed draft is retained in the cubit for a manual re-send.
      expect(h.composer.state.draft, 'will fail once');

      // Flip the transport to accept and re-send by tapping Send again.
      transport.accept = true;
      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();

      expect(h.transport.commands, hasLength(2));
      expect(h.transport.commands.last.sendText.text, 'will fail once');
      expect(
        h.transport.commands.last.sendText.roomTopic,
        'gcs/chat/smoke-test',
      );
      expect(h.composer.state.draft, isEmpty);
    },
  );

  testWidgets(
    'narrow phone layout with keyboard inset keeps the send affordance on screen and working',
    (WidgetTester tester) async {
      tester.view.physicalSize = const Size(360, 640);
      tester.view.devicePixelRatio = 1.0;
      tester.view.viewInsets = FakeViewPadding(bottom: 300);
      addTearDown(tester.view.reset);

      final _ComposerHarness h = await _ComposerHarness.pump(tester);
      _seedJoinedRooms(h.rail, <String>['smoke-test']);
      await tester.pump();
      await h.selectRoomAndReady(tester, 'smoke-test');
      await tester.enterText(_composerField, 'narrow send');

      expect(tester.takeException(), isNull, reason: 'no layout overflow');

      // The visible rect is the window minus the 300px keyboard inset.
      final Rect visible = Rect.fromLTWH(0, 0, 360, 640 - 300);
      final Rect iconRect = tester.getRect(find.byIcon(Icons.send));
      expect(visible.contains(iconRect.topLeft), isTrue, reason: '$iconRect');
      expect(
        visible.contains(iconRect.bottomRight),
        isTrue,
        reason: '$iconRect',
      );

      await tester.tap(find.byIcon(Icons.send));
      await tester.pump();
      expect(h.transport.commands, hasLength(1));
      expect(h.transport.commands.single.sendText.text, 'narrow send');
      expect(
        h.transport.commands.single.sendText.roomTopic,
        'gcs/chat/smoke-test',
      );

      // Reported widths: rail is RoomRail.kWidth (280) + 1px divider, so the
      // center column (and with it the composer) is squeezed hard.
      debugPrint(
        'narrow layout rects: window 360x640, inset 300 -> '
        'composer ${tester.getRect(find.byType(ScaffoldComposer))}, '
        'field ${tester.getRect(_composerField)}, '
        'send icon $iconRect',
      );
    },
  );

  testWidgets('send icon is 18px and sits ~2px right of the circle center', (
    WidgetTester tester,
  ) async {
    final _ComposerHarness h = await _ComposerHarness.pump(tester);
    _seedJoinedRooms(h.rail, <String>['smoke-test']);
    await tester.pump();
    await h.selectRoomAndReady(tester, 'smoke-test');

    final Finder icon = find.byIcon(Icons.send);
    expect(tester.widget<Icon>(icon).size, 18);

    // Nearest SizedBox ancestor of the icon is the 40px circle surface
    // (ScaffoldPressable's 48px target is a ConstrainedBox, and
    // ScaffoldSurface adds no SizedBox). visitAncestorElements walks
    // nearest-first, so .first is that circle.
    final Finder circle = find
        .ancestor(of: icon, matching: find.byType(SizedBox))
        .first;
    final Rect circleRect = tester.getRect(circle);
    expect(
      circleRect.width,
      40,
      reason: 'anchor is the circle, got $circleRect',
    );
    expect(
      circleRect.height,
      40,
      reason: 'anchor is the circle, got $circleRect',
    );

    // Icons.send is left-weighted; the 4px left inset shifts the glyph
    // center half that (2px) right of the circle center.
    final double dx = tester.getCenter(icon).dx - tester.getCenter(circle).dx;
    expect(dx, closeTo(2.0, 1.0), reason: 'dx=$dx');
  });

  group(
    'composer screenshots',
    () {
      setUpAll(() {
        _shotsDir.createSync(recursive: true);
        return _loadShotFonts();
      });

      testWidgets('shot: desktop 1440x900 ready with typed draft', (
        WidgetTester tester,
      ) async {
        await _captureReadyShell(
          tester,
          physical: const Size(1440, 900),
          name: 'desktop-1440x900',
        );
      });

      testWidgets('shot: desktop 1024x768 ready with typed draft', (
        WidgetTester tester,
      ) async {
        await _captureReadyShell(
          tester,
          physical: const Size(1024, 768),
          name: 'desktop-1024x768',
        );
      });

      testWidgets('shot: tablet 768x1024 ready with typed draft', (
        WidgetTester tester,
      ) async {
        await _captureReadyShell(
          tester,
          physical: const Size(768, 1024),
          name: 'tablet-768x1024',
        );
      });

      testWidgets('shot: mobile 390x844 ready with keyboard open', (
        WidgetTester tester,
      ) async {
        await _captureReadyShell(
          tester,
          physical: const Size(390, 844),
          name: 'mobile-390x844',
          keyboardInset: 336,
        );
      });

      testWidgets('shot: mobile 360x640 ready with keyboard open (smallest)', (
        WidgetTester tester,
      ) async {
        await _captureReadyShell(
          tester,
          physical: const Size(360, 640),
          name: 'mobile-360x640',
          keyboardInset: 336,
        );
      });

      testWidgets(
        'shot: mobile 390x844 draft focused, caret at end (blind-typing clip)',
        (WidgetTester tester) async {
          // Full height (no fake soft-keyboard inset): unlike the keyboard
          // variant above, this frame keeps the whole seeded flow visible so
          // the shot reads as one screen with the focused composer.
          await _captureReadyShell(
            tester,
            physical: const Size(390, 844),
            name: 'mobile-390x844-focused',
            focusCaretAtEnd: true,
          );
          // The shot's contract: the field holds focus and the caret sits
          // after the last character, so the one-line clip it shows is the
          // state a user types a long draft in. enterText focuses the field
          // and this SDK's TestTextInput.enterText pins the selection to
          // text.length — assert all three rather than trust them.
          expect(
            tester.widget<TextField>(_composerField).focusNode!.hasFocus,
            isTrue,
            reason: 'draft field focused',
          );
          final TextEditingController controller = tester
              .widget<TextField>(_composerField)
              .controller!;
          expect(
            controller.selection.baseOffset,
            _shotDraft.length,
            reason: 'caret at the end of the draft',
          );
          expect(
            tester.widget<TextField>(_composerField).maxLines,
            1,
            reason: 'composer field is single-line as wired by the shell',
          );
          // The tail must be on screen: the horizontal reveal scrolled to
          // (almost) its max, leaving only the caret padding slack.
          final ScrollPosition fieldScroll = tester
              .state<ScrollableState>(
                find
                    .descendant(
                      of: _composerField,
                      matching: find.byType(Scrollable),
                    )
                    .first,
              )
              .position;
          expect(
            fieldScroll.pixels,
            greaterThan(fieldScroll.maxScrollExtent - 24),
            reason:
                'single-line field scrolled to the caret (tail visible), '
                'pixels=${fieldScroll.pixels}, '
                'max=${fieldScroll.maxScrollExtent}',
          );
        },
      );

      testWidgets(
        'shot: desktop 1280x800 disabled (session not ready, hint shows)',
        (WidgetTester tester) async {
          tester.view.physicalSize = const Size(1280, 800);
          tester.view.devicePixelRatio = 1.0;
          addTearDown(tester.view.reset);

          final GlobalKey boundaryKey = GlobalKey();
          final _ComposerHarness h = await _ComposerHarness.pump(
            tester,
            boundaryKey: boundaryKey,
            hideDebugBanner: true,
          );
          _seedJoinedRooms(h.rail, _shotRooms);
          await tester.pump();
          await tester.tap(find.text(_shotSelectedRoom));
          await _pumpUntil(tester, () => h.composer.state.activeRoom != null);
          await _seedShotFlowAndSettle(tester, h.flow);
          await tester.pump(const Duration(milliseconds: 100));
          await _drainLayoutErrors(tester);
          await _captureWholeScreen(
            tester,
            boundaryKey,
            File('${_shotsDir.path}/disabled-desktop-1280x800.png'),
          );
        },
      );

      testWidgets('shot: desktop 1280x800 send failed (toast visible)', (
        WidgetTester tester,
      ) async {
        tester.view.physicalSize = const Size(1280, 800);
        tester.view.devicePixelRatio = 1.0;
        addTearDown(tester.view.reset);

        final GlobalKey boundaryKey = GlobalKey();
        final _ComposerHarness h = await _ComposerHarness.pump(
          tester,
          transport: _RecordingTransport()..accept = false,
          boundaryKey: boundaryKey,
          hideDebugBanner: true,
        );
        _seedJoinedRooms(h.rail, _shotRooms);
        await tester.pump();
        await h.selectRoomAndReady(tester, _shotSelectedRoom);
        await _seedShotFlowAndSettle(tester, h.flow);
        await tester.enterText(_composerField, _shotDraft);
        await tester.tap(find.byIcon(Icons.send));
        await tester.pump();
        await _pumpUntil(
          tester,
          () => find.text(kSendFailedToastTitle).evaluate().isNotEmpty,
        );
        await tester.pump(const Duration(milliseconds: 300));
        await _drainLayoutErrors(tester);
        await _captureWholeScreen(
          tester,
          boundaryKey,
          File('${_shotsDir.path}/send-failed-desktop-1280x800.png'),
        );
      });
    },
    skip: Platform.environment['COMPOSER_SHOTS_DIR'] == null
        ? 'set COMPOSER_SHOTS_DIR to capture composer screenshots'
        : false,
  );
}

// ---------------------------------------------------------------------------
// PR screenshot capture helpers (composer screenshots group only)
// ---------------------------------------------------------------------------

/// Output directory for the capture group (`COMPOSER_SHOTS_DIR`). Top-level
/// finals initialize lazily, so the always-on tests never touch the
/// environment contract.
final Directory _shotsDir = Directory(
  Platform.environment['COMPOSER_SHOTS_DIR']!,
);

/// Rooms of the shot space 'ops' (the space name is fixed inside
/// [_seedJoinedRooms]); one is selected for the ready captures.
const List<String> _shotRooms = <String>[
  'general',
  'build-status',
  'release-notes',
];

/// The room the ready captures select (the composer hint names it).
const String _shotSelectedRoom = 'build-status';

/// The typed composer draft. `_ComposerBar` wires `ScaffoldComposer` without
/// `maxLines`, so the field is SINGLE-LINE — the atom accepts `maxLines`
/// (scaffold_composer.dart:61, applied at :129 `widget.maxLines ?? 1`) but
/// the shell never passes one, and the atom sets no `keyboardType`,
/// `textInputAction` or newline/Shift+Enter handling. The draft therefore
/// renders as one horizontally scrolled row, not 3+ rows: a long message is
/// typed blind (reported as an issue-#31 finding; not changed here).
const String _shotDraft =
    'Rolled the staging build to 4.1.2. Two failures in the room-session '
    'suite, both flaky on the slave lane. Re-running now and I will post the '
    'result here before the end of the day.';

/// Newest seeded message (the long, wrapping one) — the wait-condition
/// needle for [_seedShotFlowAndSettle].
const String _shotFlowNewestText =
    'smoke suite on staging-2: 40 passed, 2 flaky (leave-rejoin race, '
    'cold-restart CRDT probe) — re-running both before we tag 4.1.2';

/// Realistic room content for the captures: pushed through the same
/// `MessageFlowCubit` path the shell tests use (const self bubbles exactly
/// like the 'pushed echo renders' test; peer bubbles via
/// `buildChatFlowItemTextBubble` so role/state/sender mapping runs). Two
/// different peer senders (full wallet addresses, truncated to the display
/// short-form by the cubit's own rule) plus self messages; the LAST item is
/// the long one, because the flow is a bottom-anchored reverse list — the
/// newest item is the one guaranteed on screen in every shot, including the
/// 360x640 keyboard-inset sliver. At 390px width the long text wraps to
/// 2-3 lines (short messages stay single-line).
void _seedShotFlow(MessageFlowCubit flow) {
  ChatMessageState peer(String id, String sender, String text) {
    return ChatMessageState()
      ..id = id
      ..role = MessageRole.MESSAGE_ROLE_USER_PEER
      ..state = MessageState.MESSAGE_STATE_COMPLETE
      ..text = text
      ..sender = sender;
  }

  flow.append(
    flow.buildChatFlowItemTextBubble(
      peer(
        'shot-m1',
        '0x71c39f8a2d4e6b0a9c8d7e6f5a4b3c2d1e0f4a5b',
        'staging-2 is back up, 4.1.2-rc1 deployed',
      ),
    ),
  );
  flow.append(
    const ChatFlowItemTextBubble(
      instanceId: 'shot-m2',
      role: 'user_self',
      text: 'nice — kicking off the smoke suite against it now',
    ),
  );
  flow.append(
    flow.buildChatFlowItemTextBubble(
      peer(
        'shot-m3',
        '0x9d2b64c1f7a3e850d6c4b2a1908f7e6d5c4b3a29',
        'db migration 0087 applied clean, no lock contention this time',
      ),
    ),
  );
  flow.append(
    const ChatFlowItemTextBubble(
      instanceId: 'shot-m4',
      role: 'user_self',
      text:
          'signed bundle is staged on the artifacts host, links in '
          'release-notes',
    ),
  );
  flow.append(
    flow.buildChatFlowItemTextBubble(
      peer(
        'shot-m5',
        '0x71c39f8a2d4e6b0a9c8d7e6f5a4b3c2d1e0f4a5b',
        _shotFlowNewestText,
      ),
    ),
  );
}

/// Seeds the shot flow and waits until the newest (long) message renders.
/// MUST run after the room selection settles: the session's room-switch seam
/// clears the flow on every active-room change
/// (`session_cubit.dart:_onRailStateChanged`), so anything seeded before the
/// selection is wiped and the pane renders empty — the bug this ordering
/// fixes.
Future<void> _seedShotFlowAndSettle(
  WidgetTester tester,
  MessageFlowCubit flow,
) async {
  _seedShotFlow(flow);
  await _pumpUntil(
    tester,
    () => find.text(_shotFlowNewestText).evaluate().isNotEmpty,
  );
}

/// Directory holding the Flutter SDK's real UI fonts. `GCS_SHOTS_FONT_DIR`
/// overrides; otherwise derived from the test runner binary
/// (`<sdk>/bin/cache/artifacts/engine/<host>/flutter_tester` -> two levels
/// up lands on `artifacts`, beside `material_fonts`).
Directory _shotFontDirectory() {
  final String? override = Platform.environment['GCS_SHOTS_FONT_DIR'];
  if (override != null) {
    return Directory(override);
  }
  final Directory artifacts = File(
    Platform.resolvedExecutable,
  ).parent.parent.parent;
  return Directory('${artifacts.path}/material_fonts');
}

/// Loads real fonts for the capture group only. The flutter_test default
/// (Ahem) draws every glyph as a black block. `GcsTheme` sets no
/// `fontFamily`, so M3 typography resolves the platform default — Roboto —
/// and the icon font covers `Icons.send`. The font FILES stay in the SDK
/// cache; nothing is committed.
Future<void> _loadShotFonts() async {
  final Directory fontDir = _shotFontDirectory();
  debugPrint('shot fonts: ${fontDir.path}');
  Future<void> load(String family, List<String> files) async {
    final FontLoader loader = FontLoader(family);
    for (final String file in files) {
      final File fontFile = File('${fontDir.path}/$file');
      if (!fontFile.existsSync()) {
        throw StateError(
          'shot font missing: ${fontFile.path} — set GCS_SHOTS_FONT_DIR to '
          'the Flutter SDK material_fonts directory',
        );
      }
      final Uint8List bytes = fontFile.readAsBytesSync();
      loader.addFont(Future<ByteData>.value(ByteData.sublistView(bytes)));
    }
    await loader.load();
  }

  await load('Roboto', <String>[
    'Roboto-Regular.ttf',
    'Roboto-Medium.ttf',
    'Roboto-Bold.ttf',
  ]);
  await load('MaterialIcons', <String>['MaterialIcons-Regular.otf']);
}

/// Consumes and reports pending frame exceptions instead of letting them
/// fail the test. The fixed shell must produce none; a BEFORE-fix one-off
/// render (old `gcs_shell.dart`, rail forced on at phone width) overflows
/// the composer action row by design, and the shot must still capture the
/// painted overflow stripes.
Future<void> _drainLayoutErrors(WidgetTester tester) async {
  for (int i = 0; i < 16; i++) {
    final dynamic pending = tester.takeException();
    if (pending == null) {
      return;
    }
    debugPrint('shot frame reported: $pending');
  }
}

/// Pumps the full shell at [physical] logical pixels (devicePixelRatio 1)
/// with the shot fixtures (space, flow, selected room, ready session) and
/// the typed draft, then captures the whole window to `[name].png`.
/// [keyboardInset] reserves a fake on-screen keyboard (viewInsets bottom)
/// so the composer sits above it.
Future<void> _captureReadyShell(
  WidgetTester tester, {
  required Size physical,
  required String name,
  double keyboardInset = 0,
  _RecordingTransport? transport,
  bool focusCaretAtEnd = false,
}) async {
  tester.view.physicalSize = physical;
  tester.view.devicePixelRatio = 1.0;
  if (keyboardInset > 0) {
    tester.view.viewInsets = FakeViewPadding(bottom: keyboardInset);
  }
  addTearDown(tester.view.reset);

  final GlobalKey boundaryKey = GlobalKey();
  final _ComposerHarness h = await _ComposerHarness.pump(
    tester,
    transport: transport,
    boundaryKey: boundaryKey,
    hideDebugBanner: true,
  );
  _seedJoinedRooms(h.rail, _shotRooms);
  await tester.pump();
  await h.selectRoomAndReady(tester, _shotSelectedRoom);
  await _seedShotFlowAndSettle(tester, h.flow);
  await tester.enterText(_composerField, _shotDraft);
  await tester.pump();
  // One more frame for the caret and the single-line field's horizontal
  // scroll offset (both settle in the frame after the edit, never a sleep).
  await tester.pump(const Duration(milliseconds: 100));
  if (focusCaretAtEnd) {
    // The single-line field's caret-into-view scroll is animated (100 ms).
    // A first enterText from an EMPTY field leaves it at offset 0 in the
    // test env (frame shows the head, caret off-screen); one value-identical
    // repeat plus two frames reliably completes the reveal, so the capture
    // shows the tail around the caret — what a user mid-draft sees.
    await tester.enterText(_composerField, _shotDraft);
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 100));
  }
  await _drainLayoutErrors(tester);
  await _captureWholeScreen(
    tester,
    boundaryKey,
    File('${_shotsDir.path}/$name.png'),
  );
}

/// Captures the whole shell window through [boundaryKey] at logical
/// resolution (devicePixelRatio 1) and writes the full-screen PNG — no
/// crop: the PR shots show rail + flow + composer together.
Future<void> _captureWholeScreen(
  WidgetTester tester,
  GlobalKey boundaryKey,
  File outFile,
) async {
  await tester.runAsync(() async {
    final RenderRepaintBoundary boundary =
        boundaryKey.currentContext!.findRenderObject()!
            as RenderRepaintBoundary;
    final ui.Image image = await boundary.toImage(pixelRatio: 1.0);
    final ByteData? bytes = await image.toByteData(
      format: ui.ImageByteFormat.png,
    );
    await outFile.writeAsBytes(
      bytes!.buffer.asUint8List(bytes.offsetInBytes, bytes.lengthInBytes),
    );
    image.dispose();
  });
}
