/// Chat shell smoke test (plan 01-11 Task 4, D-11/D-21/D-23 — RESEARCH
/// success criteria row 865).
///
/// Pumps the real [GCSChat] three-region shell with cubits injected (no FFI:
/// the session cubit is inert, readiness toggled through a test subclass).
/// Proves: rail + flow + composer render; the pushed SpaceTree renders the
/// rail tree (loading skeleton before the first push, no-spaces CTA, private
/// badge, nested + standalone sections, joined/unjoined row dimming); rail
/// selection projects onto the composer (active-room hint); the composer
/// stays disabled until session readiness; appended flow items render; the
/// send affordance publishes a send_text envelope for the active room
/// through the transport seam.
///
/// Cubits are constructed INSIDE each test body (never `setUp`): cubit
/// streams are async broadcast controllers, and only cubits created in the
/// test's own zone have their delivery microtasks flushed by
/// `tester.pump`. Async propagation uses the wait-condition template
/// (`_pumpUntil` bounded frame pumping), never sleeps.
///
/// Layout contract: mobile (the scaffold's platform notion, exercised via
/// the default android test target at a 390x844 viewport) renders the chat
/// pane full-width with the rail in a drawer behind an app-bar menu button;
/// every other platform keeps the permanent 280px rail beside the pane.
/// Tests asserting mounted-rail behavior pin
/// `TargetPlatformVariant.only(TargetPlatform.macOS)` -- the default android
/// test target runs the drawer layout, where the rail is unmounted until
/// the drawer opens.
library;

import 'package:flutter/material.dart';
import 'package:flutter_bloc/flutter_bloc.dart';
import 'package:flutter_test/flutter_test.dart';

import 'package:flutter_app/cubits/composer_cubit.dart';
import 'package:flutter_app/cubits/members_cubit.dart';
import 'package:flutter_app/cubits/message_flow_cubit.dart';
import 'package:flutter_app/cubits/rail_cubit.dart';
import 'package:flutter_app/cubits/session_cubit.dart';
import 'package:flutter_app/generated/chat/chat_message_flow.dart';
import 'package:flutter_app/generated/proto/gcs_chat.pb.dart';
import 'package:flutter_app/shell/gcs_shell.dart';
import 'package:flutter_app/shell/room_rail.dart';
import 'package:flutter_app/theme/gcs_theme.dart';
import 'package:frontend_scaffold/components/scaffold_pressable.dart';
import 'package:frontend_scaffold/components/scaffold_state_view.dart';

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
class _RecordingTransport implements GcsCommandTransport {
  final List<GcsCommand> commands = <GcsCommand>[];

  @override
  bool publishCommand(GcsCommand command) {
    commands.add(command);
    return true;
  }
}

/// Wait-condition template (never a sleep): pumps 16ms fake-clock frames
/// until [condition] holds, bounded by [maxFrames]. Covers the chained
/// async stream hops (cubits emit through an async broadcast controller, so
/// rail -> composer -> widget rebuild can span multiple event-loop turns).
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
/// children, then marks every room joined via the RoomList path (Phase 2:
/// rows render from the pushed SpaceTree; tappability derives from the
/// pushed RoomList, never local computation).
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

void main() {
  testWidgets(
    'shell renders rail + flow + composer',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final _RecordingTransport transport = _RecordingTransport();
      final ComposerCubit composer = ComposerCubit(
        transport: transport,
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      expect(find.byType(RoomRail), findsOneWidget);
      expect(find.byType(ChatMessageFlow), findsOneWidget);
      expect(find.byType(GCSChat), findsOneWidget);
      // Pre-tree rail renders the toolbar + loading skeleton, not a hardcoded
      // room list (treeReceived flag, D-02).
      expect(find.text('Spaces'), findsOneWidget);
      expect(
        tester.widget<ScaffoldStateView>(find.byType(ScaffoldStateView)).state,
        'loading',
      );
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'pushed tree + room list render rail rows (D-02/D-21)',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      _seedJoinedRooms(rail, <String>['smoke-test', 'smoke-test-2']);
      await tester.pump();

      expect(find.text('smoke-test'), findsOneWidget);
      expect(find.text('smoke-test-2'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'rail selection projects onto the composer active room',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final _RecordingTransport transport = _RecordingTransport();
      final ComposerCubit composer = ComposerCubit(
        transport: transport,
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      _seedJoinedRooms(rail, <String>['smoke-test', 'smoke-test-2']);
      await tester.pump();

      expect(find.text('Select a room to start messaging'), findsOneWidget);
      await tester.tap(find.text('smoke-test-2'));
      await _pumpUntil(tester, () => composer.state.activeRoom != null);

      expect(rail.state.activeRoom, 'gcs/chat/smoke-test-2');
      expect(composer.state.activeRoom, 'gcs/chat/smoke-test-2');
      await _pumpUntil(
        tester,
        () => find.text('Message #smoke-test-2').evaluate().isNotEmpty,
      );
      expect(find.text('Message #smoke-test-2'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'composer is disabled until the session readiness flag',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      _seedJoinedRooms(rail, <String>['smoke-test']);
      await tester.pump();
      await tester.tap(find.text('smoke-test'));
      await tester.pump();

      TextField textField() => tester.widget<TextField>(find.byType(TextField));
      expect(textField().enabled, isFalse, reason: 'not ready -> disabled');

      session.setReady(true);
      await _pumpUntil(tester, () => textField().enabled == true);
      expect(textField().enabled, isTrue);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets('appended flow items render in the center pane', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MessageFlowCubit flow = MessageFlowCubit();
    final _ReadyableSessionCubit session = _ReadyableSessionCubit(
      railCubit: rail,
      messageFlowCubit: flow,
    );
    final ComposerCubit composer = ComposerCubit(
      transport: _RecordingTransport(),
      railCubit: rail,
    );
    addTearDown(composer.close);
    addTearDown(session.close);
    addTearDown(flow.close);
    addTearDown(rail.close);

    await tester.pumpWidget(
      MaterialApp(
        theme: GcsTheme.light,
        home: GCSChat(
          sessionCubit: session,
          railCubit: rail,
          messageFlowCubit: flow,
          composerCubit: composer,
        ),
      ),
    );

    flow.append(
      const ChatFlowItemTextBubble(
        instanceId: 'm1',
        role: 'user_self',
        text: 'pushed echo renders',
      ),
    );
    await _pumpUntil(
      tester,
      () => find.text('pushed echo renders').evaluate().isNotEmpty,
    );

    expect(find.text('pushed echo renders'), findsOneWidget);
  });

  testWidgets('send affordance publishes send_text for the active room', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MessageFlowCubit flow = MessageFlowCubit();
    final _ReadyableSessionCubit session = _ReadyableSessionCubit(
      railCubit: rail,
      messageFlowCubit: flow,
    );
    final _RecordingTransport transport = _RecordingTransport();
    final ComposerCubit composer = ComposerCubit(
      transport: transport,
      railCubit: rail,
    );
    addTearDown(composer.close);
    addTearDown(session.close);
    addTearDown(flow.close);
    addTearDown(rail.close);

    await tester.pumpWidget(
      MaterialApp(
        theme: GcsTheme.light,
        home: GCSChat(
          sessionCubit: session,
          railCubit: rail,
          messageFlowCubit: flow,
          composerCubit: composer,
        ),
      ),
    );

    _seedJoinedRooms(rail, <String>['smoke-test', 'smoke-test-2']);
    await tester.pump();
    // Selection runs through the mobile drawer flow. This test stays on
    // the default android target on purpose: the send button's
    // field-focus -> TextInputAction.send path below is touch-platform
    // behavior (on desktop the button's own Focus node takes primary
    // focus on tap).
    await tester.tap(find.byIcon(Icons.menu));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    await tester.tap(find.text('smoke-test-2'));
    await _pumpUntil(tester, () => composer.state.activeRoom != null);
    // Let the selection-triggered drawer close settle before typing.
    await _pumpUntil(tester, () => find.byType(RoomRail).evaluate().isEmpty);
    session.setReady(true);
    await _pumpUntil(
      tester,
      () => tester.widget<TextField>(find.byType(TextField)).enabled == true,
    );
    // Type into the composer FIELD (not the cubit) so the tap exercises the
    // real send-icon path: field focus -> TextInputAction.send -> onSubmit ->
    // updateDraft + send. Seeding the cubit draft directly would mask a send
    // button that never forwards the typed text (Codex PR #12 review).
    await tester.enterText(find.byType(TextField), 'hello from the shell');

    await tester.tap(find.byIcon(Icons.send));
    await tester.pump();

    expect(transport.commands, hasLength(1));
    expect(
      transport.commands.single.whichPayload(),
      GcsCommand_Payload.sendText,
    );
    expect(
      transport.commands.single.sendText.roomTopic,
      'gcs/chat/smoke-test-2',
    );
    expect(transport.commands.single.sendText.text, 'hello from the shell');
  });

  testWidgets(
    'rail shows the loading skeleton until the first SpaceTree push',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      // Fresh rail (treeReceived false): skeleton, never the empty state.
      expect(find.byType(ScaffoldStateView), findsOneWidget);
      expect(
        tester.widget<ScaffoldStateView>(find.byType(ScaffoldStateView)).state,
        'loading',
      );
      // The toolbar (and its create affordance) stays visible while loading.
      expect(find.text('Spaces'), findsOneWidget);
      expect(find.bySemanticsLabel('Create space or room'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'empty catalog shows the no-spaces empty state with CTA',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      rail.setTree(<SpaceRecord>[], <RoomRecord>[]);
      await tester.pump();

      expect(find.text('No spaces yet'), findsOneWidget);
      expect(
        find.text(
          'Spaces organize your rooms. Create your first space to get started.',
        ),
        findsOneWidget,
      );
      expect(find.text('Create space'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'private space renders the Private badge, public space none',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      rail.setTree(<SpaceRecord>[
        SpaceRecord()
          ..id = 'space-priv'
          ..name = 'ops'
          ..isPublic = false,
        SpaceRecord()
          ..id = 'space-pub'
          ..name = 'eng'
          ..isPublic = true,
      ], <RoomRecord>[]);
      await tester.pump();

      expect(find.text('ops'), findsOneWidget);
      expect(find.text('eng'), findsOneWidget);
      // Exactly one badge: the private space only (privacy is signaled by
      // exception).
      expect(find.text('Private'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'nested and standalone rooms render under their sections',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      rail.setTree(
        <SpaceRecord>[
          SpaceRecord()
            ..id = 'space-1'
            ..name = 'ops',
        ],
        <RoomRecord>[
          RoomRecord()
            ..id = 'room-1'
            ..name = 'general'
            ..parentSpaceId = 'space-1',
          RoomRecord()
            ..id = 'room-2'
            ..name = 'lounge',
        ],
      );
      await tester.pump();

      // Nested room under the (default-expanded) space; standalone room under
      // the Rooms section header.
      expect(find.text('general'), findsOneWidget);
      expect(find.text('lounge'), findsOneWidget);
      expect(find.text('Rooms'), findsOneWidget);

      // No standalone rooms -> the Rooms section hides entirely.
      rail.setTree(
        <SpaceRecord>[
          SpaceRecord()
            ..id = 'space-1'
            ..name = 'ops',
        ],
        <RoomRecord>[
          RoomRecord()
            ..id = 'room-1'
            ..name = 'general'
            ..parentSpaceId = 'space-1',
        ],
      );
      await tester.pump();
      expect(find.text('Rooms'), findsNothing);
      expect(find.text('general'), findsOneWidget);
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'unjoined room rows are disabled until the RoomList joins them (D-04)',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      rail.setTree(
        <SpaceRecord>[
          SpaceRecord()
            ..id = 'space-1'
            ..name = 'ops',
        ],
        <RoomRecord>[
          RoomRecord()
            ..id = 'room-1'
            ..name = 'general'
            ..parentSpaceId = 'space-1',
        ],
      );
      await tester.pump();

      ScaffoldPressable roomRow() => tester.widget<ScaffoldPressable>(
        find
            .ancestor(
              of: find.text('general'),
              matching: find.byType(ScaffoldPressable),
            )
            .first,
      );
      // Catalog-but-not-joined: dimmed + non-tappable (T-02-11).
      expect(roomRow().disabled, isTrue);

      // The joined push un-dims the row (criterion-3 observable).
      rail.setRooms(<String>['gcs/chat/room-1']);
      await tester.pump();
      expect(roomRow().disabled, isFalse);

      // The un-dimmed row selects through the normal tap path.
      await tester.tap(find.text('general'));
      await _pumpUntil(tester, () => rail.state.activeRoom != null);
      expect(rail.state.activeRoom, 'gcs/chat/room-1');
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets(
    'rail exposes Join/Members affordances and a MembersCubit',
    (WidgetTester tester) async {
      final RailCubit rail = RailCubit();
      final MembersCubit members = MembersCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(members.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            membersCubit: members,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );

      _seedJoinedRooms(rail, <String>['smoke-test']);
      await tester.pump();

      // The toolbar "Join" entry point persists in every rail state and the
      // space node carries its per-scope "Members" affordance (04-UI-SPEC rail
      // entry points).
      expect(find.bySemanticsLabel('Join via invite link'), findsOneWidget);
      expect(find.bySemanticsLabel('View members of ops'), findsOneWidget);

      // GCSChat provides the injected MembersCubit to the rail subtree (the
      // viewer-role gate would otherwise throw on the missing provider).
      final BuildContext railContext = tester.element(find.byType(RoomRail));
      expect(railContext.read<MembersCubit>(), same(members));
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );

  testWidgets('mobile: rail lives in a drawer; pane owns the full width', (
    WidgetTester tester,
  ) async {
    // 390x844 phone viewport. The binding runs kIsWeb false on the default
    // android platform, so ScaffoldBreakpoints.getPlatform resolves mobile
    // regardless of width.
    tester.view.devicePixelRatio = 1.0;
    tester.view.physicalSize = const Size(390, 844);
    addTearDown(tester.view.reset);

    final RailCubit rail = RailCubit();
    final MessageFlowCubit flow = MessageFlowCubit();
    final _ReadyableSessionCubit session = _ReadyableSessionCubit(
      railCubit: rail,
      messageFlowCubit: flow,
    );
    final ComposerCubit composer = ComposerCubit(
      transport: _RecordingTransport(),
      railCubit: rail,
    );
    addTearDown(composer.close);
    addTearDown(session.close);
    addTearDown(flow.close);
    addTearDown(rail.close);

    await tester.pumpWidget(
      MaterialApp(
        theme: GcsTheme.light,
        home: GCSChat(
          sessionCubit: session,
          railCubit: rail,
          messageFlowCubit: flow,
          composerCubit: composer,
        ),
      ),
    );
    _seedJoinedRooms(rail, <String>['smoke-test', 'smoke-test-2']);
    await tester.pump();

    // Phone width lays out with no overflow: the pane spans the full width
    // and the rail is not mounted until the drawer opens.
    expect(tester.takeException(), isNull);
    expect(find.byType(AppBar), findsOneWidget);
    expect(find.byType(RoomRail), findsNothing);
    expect(find.byType(ChatMessageFlow), findsOneWidget);
    expect(tester.getSize(find.byType(ChatMessageFlow)).width, 390);

    // The menu button opens the drawer and mounts the rail.
    await tester.tap(find.byIcon(Icons.menu));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.byType(RoomRail), findsOneWidget);
    expect(find.text('smoke-test-2'), findsOneWidget);

    // Picking a joined room activates it (rail + composer) and closes the
    // drawer (unmounting the rail once the close animation settles).
    await tester.tap(find.text('smoke-test-2'));
    await _pumpUntil(tester, () => composer.state.activeRoom != null);
    expect(rail.state.activeRoom, 'gcs/chat/smoke-test-2');
    expect(composer.state.activeRoom, 'gcs/chat/smoke-test-2');
    await _pumpUntil(tester, () => find.byType(RoomRail).evaluate().isEmpty);
    expect(find.byType(RoomRail), findsNothing);
    expect(tester.takeException(), isNull);
  });

  testWidgets('mobile: drawer closes via the scrim and system back', (
    WidgetTester tester,
  ) async {
    tester.view.devicePixelRatio = 1.0;
    tester.view.physicalSize = const Size(390, 844);
    addTearDown(tester.view.reset);

    final RailCubit rail = RailCubit();
    final MessageFlowCubit flow = MessageFlowCubit();
    final _ReadyableSessionCubit session = _ReadyableSessionCubit(
      railCubit: rail,
      messageFlowCubit: flow,
    );
    final ComposerCubit composer = ComposerCubit(
      transport: _RecordingTransport(),
      railCubit: rail,
    );
    addTearDown(composer.close);
    addTearDown(session.close);
    addTearDown(flow.close);
    addTearDown(rail.close);

    await tester.pumpWidget(
      MaterialApp(
        theme: GcsTheme.light,
        home: GCSChat(
          sessionCubit: session,
          railCubit: rail,
          messageFlowCubit: flow,
          composerCubit: composer,
        ),
      ),
    );
    _seedJoinedRooms(rail, <String>['smoke-test']);
    await tester.pump();

    // Open, then close by tapping the scrim right of the 280px drawer.
    await tester.tap(find.byIcon(Icons.menu));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.byType(RoomRail), findsOneWidget);
    await tester.tapAt(const Offset(340, 100));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.byType(RoomRail), findsNothing);

    // Open again; system back closes it too (the drawer registers local
    // history on the route).
    await tester.tap(find.byIcon(Icons.menu));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.byType(RoomRail), findsOneWidget);
    await tester.binding.handlePopRoute();
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.byType(RoomRail), findsNothing);
  });

  testWidgets(
    'desktop: permanent rail beside the pane, no mobile chrome',
    (WidgetTester tester) async {
      tester.view.devicePixelRatio = 1.0;
      tester.view.physicalSize = const Size(1280, 800);
      addTearDown(tester.view.reset);

      final RailCubit rail = RailCubit();
      final MessageFlowCubit flow = MessageFlowCubit();
      final _ReadyableSessionCubit session = _ReadyableSessionCubit(
        railCubit: rail,
        messageFlowCubit: flow,
      );
      final ComposerCubit composer = ComposerCubit(
        transport: _RecordingTransport(),
        railCubit: rail,
      );
      addTearDown(composer.close);
      addTearDown(session.close);
      addTearDown(flow.close);
      addTearDown(rail.close);

      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: GCSChat(
            sessionCubit: session,
            railCubit: rail,
            messageFlowCubit: flow,
            composerCubit: composer,
          ),
        ),
      );
      _seedJoinedRooms(rail, <String>['smoke-test']);
      await tester.pump();

      expect(tester.takeException(), isNull);
      // No mobile chrome: no app bar, no menu button, no drawer slot.
      expect(find.byType(AppBar), findsNothing);
      expect(find.byIcon(Icons.menu), findsNothing);
      expect(tester.widget<Scaffold>(find.byType(Scaffold)).drawer, isNull);
      // The permanent rail sits in the Row at its contract width, and the
      // pane takes what remains (1280 - 280 rail - 1 divider).
      expect(find.byType(RoomRail), findsOneWidget);
      expect(tester.getSize(find.byType(RoomRail)).width, RoomRail.kWidth);
      expect(
        tester.getSize(find.byType(ChatMessageFlow)).width,
        1280 - RoomRail.kWidth - 1,
      );
    },
    variant: TargetPlatformVariant.only(TargetPlatform.macOS),
  );
}
