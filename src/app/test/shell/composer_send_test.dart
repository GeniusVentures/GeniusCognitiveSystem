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
/// `COMPOSER_SHOTS_DIR` is set; it writes PNGs of the shell composer area
/// (cropped from a full-shell RepaintBoundary capture).
library;

import 'dart:io' show Directory, File, Platform;
import 'dart:typed_data' show ByteData;
import 'dart:ui'
    as ui
    show Canvas, Image, ImageByteFormat, Paint, PictureRecorder, Tristate;

import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart' show RenderBox, RenderRepaintBoundary;
import 'package:flutter/semantics.dart' show SemanticsData;
import 'package:flutter/services.dart' show LogicalKeyboardKey;
import 'package:flutter_test/flutter_test.dart';

import 'package:flutter_app/cubits/composer_cubit.dart';
import 'package:flutter_app/cubits/message_flow_cubit.dart';
import 'package:flutter_app/cubits/rail_cubit.dart';
import 'package:flutter_app/cubits/session_cubit.dart';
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
  static Future<_ComposerHarness> pump(
    WidgetTester tester, {
    _RecordingTransport? transport,
    GlobalKey? boundaryKey,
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
    await tester.pumpWidget(
      MaterialApp(
        theme: GcsTheme.light,
        home: boundaryKey == null
            ? shell
            : RepaintBoundary(key: boundaryKey, child: shell),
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

  /// Selects [room] in the rail and flips the session ready, waiting for both
  /// projections (composer active room, enabled text field). Taps the rail row
  /// when the rail is present; drives [RailCubit.selectRoom] directly at
  /// narrow widths, where the shell omits the rail (no room row to tap).
  Future<void> selectRoomAndReady(WidgetTester tester, String room) async {
    if (find.text(room).evaluate().isNotEmpty) {
      await tester.tap(find.text(room));
    } else {
      rail.selectRoom('gcs/chat/$room');
      await tester.pump();
    }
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

    await tester.tap(find.text('room-b'));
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
      await tester.tap(find.text('smoke-test'));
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

  group(
    'composer screenshots',
    () {
      late final Directory shotsDir = Directory(
        Platform.environment['COMPOSER_SHOTS_DIR']!,
      );

      setUpAll(() => shotsDir.createSync(recursive: true));

      testWidgets('ready with typed draft', (WidgetTester tester) async {
        final GlobalKey boundaryKey = GlobalKey();
        final _ComposerHarness h = await _ComposerHarness.pump(
          tester,
          boundaryKey: boundaryKey,
        );
        _seedJoinedRooms(h.rail, <String>['smoke-test']);
        await tester.pump();
        await h.selectRoomAndReady(tester, 'smoke-test');
        await tester.enterText(_composerField, 'hello from the shot');
        await tester.pump();
        await _captureComposerArea(
          tester,
          boundaryKey,
          File('${shotsDir.path}/composer-ready-typed.png'),
        );
      });

      testWidgets('disabled (session not ready)', (WidgetTester tester) async {
        final GlobalKey boundaryKey = GlobalKey();
        final _ComposerHarness h = await _ComposerHarness.pump(
          tester,
          boundaryKey: boundaryKey,
        );
        _seedJoinedRooms(h.rail, <String>['smoke-test']);
        await tester.pump();
        await tester.tap(find.text('smoke-test'));
        await _pumpUntil(tester, () => h.composer.state.activeRoom != null);
        await tester.pump();
        await _captureComposerArea(
          tester,
          boundaryKey,
          File('${shotsDir.path}/composer-disabled.png'),
        );
      });

      testWidgets('narrow with keyboard inset', (WidgetTester tester) async {
        tester.view.physicalSize = const Size(360, 640);
        tester.view.devicePixelRatio = 1.0;
        tester.view.viewInsets = FakeViewPadding(bottom: 300);
        addTearDown(tester.view.reset);

        final GlobalKey boundaryKey = GlobalKey();
        final _ComposerHarness h = await _ComposerHarness.pump(
          tester,
          boundaryKey: boundaryKey,
        );
        _seedJoinedRooms(h.rail, <String>['smoke-test']);
        await tester.pump();
        await h.selectRoomAndReady(tester, 'smoke-test');
        await tester.enterText(_composerField, 'narrow keyboard');
        await tester.pump();
        await _captureComposerArea(
          tester,
          boundaryKey,
          File('${shotsDir.path}/composer-narrow-inset.png'),
        );
      });
    },
    skip: Platform.environment['COMPOSER_SHOTS_DIR'] == null
        ? 'set COMPOSER_SHOTS_DIR to capture composer screenshots'
        : false,
  );
}

/// Captures the whole shell through [boundaryKey] at logical resolution and
/// writes the composer area (16px context margin) cropped out of it.
Future<void> _captureComposerArea(
  WidgetTester tester,
  GlobalKey boundaryKey,
  File outFile,
) async {
  await tester.runAsync(() async {
    final RenderRepaintBoundary boundary =
        boundaryKey.currentContext!.findRenderObject()!
            as RenderRepaintBoundary;
    final ui.Image full = await boundary.toImage(pixelRatio: 1.0);
    final RenderBox composerBox = tester.renderObject(
      find.byType(ScaffoldComposer),
    );
    final Rect composerRect = Rect.fromPoints(
      composerBox.localToGlobal(Offset.zero),
      composerBox.localToGlobal(composerBox.size.bottomRight(Offset.zero)),
    );
    final Rect src = composerRect
        .inflate(16)
        .intersect(
          Rect.fromLTWH(0, 0, full.width.toDouble(), full.height.toDouble()),
        );
    final ui.PictureRecorder recorder = ui.PictureRecorder();
    final ui.Canvas canvas = ui.Canvas(recorder);
    canvas.drawImageRect(full, src, Offset.zero & src.size, ui.Paint());
    final ui.Image cropped = await recorder.endRecording().toImage(
      src.width.ceil(),
      src.height.ceil(),
    );
    final ByteData? bytes = await cropped.toByteData(
      format: ui.ImageByteFormat.png,
    );
    await outFile.writeAsBytes(
      bytes!.buffer.asUint8List(bytes.offsetInBytes, bytes.lengthInBytes),
    );
    full.dispose();
    cropped.dispose();
  });
}
