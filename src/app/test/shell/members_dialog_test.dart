/// MembersDialog widget tests (plan 04-07 Task 3, D-04/D-07/D-08).
///
/// Drives the frozen [showMembersDialog] entry point against a recording
/// [GcsCommandTransport] double with an injected [MembersCubit] (no FFI): the
/// pushed roster renders its role badges and the "You" marker, an empty push
/// renders the UI-SPEC empty state, the "Invite members" CTA publishes an
/// invite for the scope, and a dormant member op renders its "Pending
/// removal" badge plus the Super Admin's approve affordance, whose tap
/// publishes the data-only approve command. The invite-copy tests (issue
/// #30) gate the same entry point behind a stubbed clipboard channel: the
/// success pill only exists once the write lands, a refused write toasts a
/// retryable error, and none of it ever publishes a second invite.
/// Bounded-frame pumping throughout -- never a sleep.
library;

import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart'
    show MethodCall, PlatformException, SystemChannels;
import 'package:flutter_bloc/flutter_bloc.dart';
import 'package:flutter_test/flutter_test.dart';

import 'package:frontend_scaffold/components/bottom_drawer/bottom_drawer.dart';
import 'package:frontend_scaffold/components/scaffold_pressable.dart';
import 'package:frontend_scaffold/components/toast/toast_widget.dart';

import 'package:flutter_app/cubits/members_cubit.dart';
import 'package:flutter_app/cubits/session_cubit.dart';
import 'package:flutter_app/generated/proto/gcs_chat.pb.dart';
import 'package:flutter_app/shell/members_dialog.dart';
import 'package:flutter_app/theme/gcs_theme.dart';

/// Transport double recording published command envelopes (D-27 seam).
class _RecordingTransport implements GcsCommandTransport {
  /// Every command handed to the seam, in order.
  final List<GcsCommand> commands = <GcsCommand>[];

  @override
  bool publishCommand(GcsCommand command) {
    commands.add(command);
    return true;
  }
}

/// Pushes one scope-keyed invite link into [session] (the C++ authority seam).
void _pushInviteLink(SessionCubit session, String scopeId, String url) {
  session.handlePushedBytes(
    (GcsEvent()
          ..inviteLink = (InviteLink()
            ..scopeId = scopeId
            ..url = url))
        .writeToBuffer(),
  );
}

/// Clipboard channel double: records every `Clipboard.setData` payload and
/// routes each write through a test-held gate. An open gate holds the write
/// pending (a slow platform channel), [succeed] completes it, [fail] rejects
/// it, and [rearm] arms a fresh gate for a retried write.
class _ClipboardFake {
  _ClipboardFake(WidgetTester tester) {
    tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(
      SystemChannels.platform,
      _handle,
    );
    addTearDown(() {
      tester.binding.defaultBinaryMessenger.setMockMethodCallHandler(
        SystemChannels.platform,
        null,
      );
    });
  }

  /// Answers only the clipboard method; every other platform message is a
  /// no-op null so unrelated channel traffic passes through.
  Future<Object?> _handle(MethodCall call) async {
    if (call.method != 'Clipboard.setData') {
      return null;
    }
    copiedTexts.add(
      (call.arguments as Map<Object?, Object?>)['text'] as String?,
    );
    await _gate.future;
    return null;
  }

  /// Every text handed to the clipboard, in write order.
  final List<String?> copiedTexts = <String?>[];

  Completer<void> _gate = Completer<void>();

  /// Resolves the in-flight write successfully.
  void succeed() => _gate.complete();

  /// Rejects the in-flight write (the platform refuses the clipboard).
  void fail() => _gate.completeError(
    PlatformException(code: 'clipboard', message: 'clipboard write rejected'),
  );

  /// Arms a fresh gate so the next write settles independently.
  void rearm() => _gate = Completer<void>();
}

/// The link every invite-copy test mints (asserted verbatim on the write).
const String _kTestInviteLink = 'gcs://invite/space-1-token';

/// Opens the invite view with a pushed link for `space-1`: the roster's
/// Super Admin taps "Invite members", and the minted link is already pushed
/// so the view renders immediately (no local optimism to wait for).
Future<void> _openInviteViewWithLink(
  WidgetTester tester,
  _RecordingTransport transport,
) async {
  final MembersCubit members = MembersCubit();
  addTearDown(members.close);
  final SessionCubit session = SessionCubit();
  addTearDown(session.close);
  members.setMembers('space-1', <MemberRecord>[
    MemberRecord()
      ..address = '0xself'
      ..role = Role.ROLE_SUPER_ADMIN,
  ], '0xself');
  _pushInviteLink(session, 'space-1', _kTestInviteLink);

  await _openMembersDialog(
    tester,
    members: members,
    transport: transport,
    session: session,
  );
  await tester.tap(find.text('Invite members'));
  await tester.pump();
  await tester.pump(const Duration(milliseconds: 300));
}

/// Pumps a resolved clipboard write to its toast: the mock-channel round
/// trip settles across one pump boundary before the toast entry can build,
/// so a single plain pump still shows nothing (verified by probe). Two
/// bounded frames, never a sleep.
Future<void> _settleWrite(WidgetTester tester) async {
  await tester.pump();
  await tester.pump(const Duration(milliseconds: 100));
}

/// Pumps the host app with the injected [MembersCubit] provider ABOVE the
/// `MaterialApp` so the modal drawer route (pushed onto the app's Navigator
/// overlay) still resolves it, then opens the member list through the frozen
/// entry point.
Future<void> _openMembersDialog(
  WidgetTester tester, {
  required MembersCubit members,
  required GcsCommandTransport transport,
  SessionCubit? session,
  String scopeId = 'space-1',
  String scopeName = 'ops',
}) async {
  Widget app = MaterialApp(
    theme: GcsTheme.light,
    home: const Scaffold(body: SizedBox()),
  );
  if (session != null) {
    // Above the MaterialApp so the modal drawer route still resolves it.
    app = BlocProvider<SessionCubit>.value(value: session, child: app);
  }
  await tester.pumpWidget(
    BlocProvider<MembersCubit>.value(value: members, child: app),
  );
  final BuildContext context = tester.state(find.byType(Scaffold)).context;
  unawaited(
    showMembersDialog(
      context: context,
      transport: transport,
      scopeId: scopeId,
      scopeName: scopeName,
    ),
  );
  // Complete the entrance transition so hit testing is stable.
  await tester.pump(const Duration(milliseconds: 300));
}

void main() {
  testWidgets('roster renders role badges and the You marker', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xcreator'
        ..role = Role.ROLE_SUPER_ADMIN,
      MemberRecord()
        ..address = '0xguest'
        ..role = Role.ROLE_GUEST,
    ], '0xguest');

    await _openMembersDialog(
      tester,
      members: members,
      transport: _RecordingTransport(),
    );

    expect(find.text('Super Admin'), findsOneWidget);
    expect(find.text('Guest'), findsOneWidget);
    expect(find.text('You'), findsOneWidget);
  });

  testWidgets('empty roster renders the no-members state', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    members.setMembers('space-1', <MemberRecord>[], '0xself');

    await _openMembersDialog(
      tester,
      members: members,
      transport: _RecordingTransport(),
    );

    expect(find.text('No members yet'), findsOneWidget);
    expect(
      find.text('Invite someone to this space to get started.'),
      findsOneWidget,
    );
  });

  testWidgets('Invite members publishes an invite for the scope', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    final _RecordingTransport transport = _RecordingTransport();
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
    ], '0xself');

    await _openMembersDialog(tester, members: members, transport: transport);

    await tester.tap(find.text('Invite members'));
    await tester.pump();

    expect(transport.commands, hasLength(1));
    expect(transport.commands.single.hasInvite(), isTrue);
    expect(transport.commands.single.invite.scopeId, 'space-1');

    // Settle the invite-view drawer opened by the accepted publish so no
    // route transition outlives the test.
    await tester.pump(const Duration(milliseconds: 300));
  });

  testWidgets('invite view renders the link minted for its scope (WR-07)', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    final SessionCubit session = SessionCubit();
    addTearDown(session.close);
    final _RecordingTransport transport = _RecordingTransport();
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
    ], '0xself');
    _pushInviteLink(session, 'space-1', 'gcs://invite/space-1-token');

    await _openMembersDialog(
      tester,
      members: members,
      transport: transport,
      session: session,
    );

    await tester.tap(find.text('Invite members'));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));

    expect(find.text('gcs://invite/space-1-token'), findsOneWidget);
  });

  testWidgets("invite view does not render another scope's link (WR-07)", (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    final SessionCubit session = SessionCubit();
    addTearDown(session.close);
    final _RecordingTransport transport = _RecordingTransport();
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
    ], '0xself');
    _pushInviteLink(session, 'space-2', 'gcs://invite/space-2-token');

    await _openMembersDialog(
      tester,
      members: members,
      transport: transport,
      session: session,
    );

    await tester.tap(find.text('Invite members'));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));

    // T-04-10-01: space-2's capability token never surfaces in space-1's
    // invite view; the view stays in its loading sub-state.
    expect(find.text('gcs://invite/space-2-token'), findsNothing);
    expect(find.text(kInviteViewHelper), findsNothing);
  });

  testWidgets('closing the invite view clears its pending link (T-04-10-02)', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    final SessionCubit session = SessionCubit();
    addTearDown(session.close);
    final _RecordingTransport transport = _RecordingTransport();
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
    ], '0xself');
    _pushInviteLink(session, 'space-1', 'gcs://invite/space-1-token');

    await _openMembersDialog(
      tester,
      members: members,
      transport: transport,
      session: session,
    );

    await tester.tap(find.text('Invite members'));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(
      session.pendingInviteLinkFor('space-1'),
      'gcs://invite/space-1-token',
    );

    await tester.tap(find.text(kInviteViewDoneLabel));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));

    expect(session.pendingInviteLinkFor('space-1'), isNull);
  });

  testWidgets(
    'copy confirmation waits for the write and ignores a second tap (issue #30)',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport();
      await _openInviteViewWithLink(tester, transport);
      final _ClipboardFake clipboard = _ClipboardFake(tester);

      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();

      // Write still in flight: no confirmation may exist before it lands,
      // and a second tap must not start a second write (one toast at most).
      expect(find.byType(ToastWidget), findsNothing);
      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();

      clipboard.succeed();
      await _settleWrite(tester);

      expect(find.text(kInviteLinkCopiedMessage), findsOneWidget);
      expect(clipboard.copiedTexts, <String>[_kTestInviteLink]);
      // The copy path publishes nothing: the invite command from opening
      // the view is still the only one.
      expect(transport.commands, hasLength(1));
    },
  );

  testWidgets('a landed copy writes the exact link and confirms once', (
    WidgetTester tester,
  ) async {
    final _RecordingTransport transport = _RecordingTransport();
    await _openInviteViewWithLink(tester, transport);
    final _ClipboardFake clipboard = _ClipboardFake(tester);

    await tester.tap(find.text(kCopyLinkLabel));
    await tester.pump();
    clipboard.succeed();
    await _settleWrite(tester);

    expect(find.text(kInviteLinkCopiedMessage), findsOneWidget);
    expect(clipboard.copiedTexts, <String>[_kTestInviteLink]);
    expect(transport.commands.single.hasInvite(), isTrue);
  });

  testWidgets(
    'a refused write toasts a retryable error and never the link (issue #30)',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport();
      await _openInviteViewWithLink(tester, transport);
      final _ClipboardFake clipboard = _ClipboardFake(tester);

      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();
      clipboard.fail();
      await _settleWrite(tester);

      expect(find.text(kInviteLinkCopiedMessage), findsNothing);
      expect(find.text(kErrorCouldNotCopyLink), findsOneWidget);
      expect(find.text(kInviteLinkCopyFailedMessage), findsOneWidget);
      // Neither the capability URL nor the platform error text may reach
      // the toast; the body names the recovery action instead.
      expect(
        find.descendant(
          of: find.byType(ToastWidget),
          matching: find.text(_kTestInviteLink),
        ),
        findsNothing,
      );
      expect(
        find.descendant(
          of: find.byType(ToastWidget),
          matching: find.text('clipboard write rejected'),
        ),
        findsNothing,
      );
      // The view stays open with the link so Copy link can be tapped again.
      expect(find.text(_kTestInviteLink), findsOneWidget);
      expect(find.text(kCopyLinkLabel), findsOneWidget);
      expect(transport.commands, hasLength(1));
    },
  );

  testWidgets(
    'retrying after a refusal re-copies the same link, publishes nothing',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport();
      await _openInviteViewWithLink(tester, transport);
      final _ClipboardFake clipboard = _ClipboardFake(tester);

      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();
      clipboard.fail();
      await _settleWrite(tester);

      clipboard.rearm();
      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();
      clipboard.succeed();
      await _settleWrite(tester);

      expect(find.text(kInviteLinkCopiedMessage), findsOneWidget);
      expect(clipboard.copiedTexts, <String>[
        _kTestInviteLink,
        _kTestInviteLink,
      ]);
      expect(transport.commands, hasLength(1));
    },
  );

  testWidgets(
    'closing the invite view before the write lands shows no toast (success)',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport();
      await _openInviteViewWithLink(tester, transport);
      final _ClipboardFake clipboard = _ClipboardFake(tester);

      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();
      await tester.tap(find.text(kInviteViewDoneLabel));
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 300));

      clipboard.succeed();
      await _settleWrite(tester);

      expect(find.byType(ToastWidget), findsNothing);
      expect(tester.takeException(), isNull);
      expect(transport.commands, hasLength(1));
    },
  );

  testWidgets(
    'closing the invite view before a refused write shows no toast and throws nothing',
    (WidgetTester tester) async {
      final _RecordingTransport transport = _RecordingTransport();
      await _openInviteViewWithLink(tester, transport);
      final _ClipboardFake clipboard = _ClipboardFake(tester);

      await tester.tap(find.text(kCopyLinkLabel));
      await tester.pump();
      await tester.tap(find.text(kInviteViewDoneLabel));
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 300));

      clipboard.fail();
      await _settleWrite(tester);

      expect(find.byType(ToastWidget), findsNothing);
      expect(tester.takeException(), isNull);
      expect(transport.commands, hasLength(1));
    },
  );

  testWidgets('pending row renders the Pending removal badge and approve', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
      MemberRecord()
        ..address = '0xbeef'
        ..role = Role.ROLE_MEMBER
        ..pendingAction = PendingAction.PENDING_ACTION_REMOVE,
    ], '0xself');

    await _openMembersDialog(
      tester,
      members: members,
      transport: _RecordingTransport(),
    );

    expect(find.text('Pending removal'), findsOneWidget);
    // The drawer's roster scroll node merges its descendants' semantics into
    // one label, so an exact `bySemanticsLabel` finder cannot isolate the
    // affordance; assert the pressable's accessible name (WCAG 4.1.2) directly.
    expect(
      find.byWidgetPredicate(
        (Widget widget) =>
            widget is ScaffoldPressable &&
            widget.semanticLabel == 'Approve removal of 0xbeef',
      ),
      findsOneWidget,
    );
  });

  testWidgets('approve publishes the approve command for the target', (
    WidgetTester tester,
  ) async {
    final MembersCubit members = MembersCubit();
    addTearDown(members.close);
    final _RecordingTransport transport = _RecordingTransport();
    members.setMembers('space-1', <MemberRecord>[
      MemberRecord()
        ..address = '0xself'
        ..role = Role.ROLE_SUPER_ADMIN,
      MemberRecord()
        ..address = '0xbeef'
        ..role = Role.ROLE_MEMBER
        ..pendingAction = PendingAction.PENDING_ACTION_REMOVE,
    ], '0xself');

    await _openMembersDialog(tester, members: members, transport: transport);

    await tester.tap(find.byIcon(Icons.check_circle_outline));
    await tester.pump();

    expect(transport.commands, hasLength(1));
    final GcsCommand command = transport.commands.single;
    expect(command.hasApprove(), isTrue);
    expect(command.approve.scopeId, 'space-1');
    expect(command.approve.target, '0xbeef');
    expect(find.byType(BottomDrawer), findsOneWidget);
  });

  testWidgets(
    'roster resolves when the provider lives below the MaterialApp (route scoping)',
    (WidgetTester tester) async {
      final MembersCubit members = MembersCubit();
      addTearDown(members.close);
      members.setMembers('space-1', <MemberRecord>[
        MemberRecord()
          ..address = '0xcreator'
          ..role = Role.ROLE_SUPER_ADMIN,
      ], '0xcreator');

      // The real app's topology: GCSChat provides MembersCubit BELOW the
      // MaterialApp (home:), while the dialog route mounts under the
      // Navigator above it. The dialog must therefore carry the cubit in,
      // not resolve it from the route context (UAT finding 2026-11-02).
      await tester.pumpWidget(
        MaterialApp(
          theme: GcsTheme.light,
          home: BlocProvider<MembersCubit>.value(
            value: members,
            child: const Scaffold(body: SizedBox()),
          ),
        ),
      );
      final BuildContext context = tester.state(find.byType(Scaffold)).context;
      unawaited(
        showMembersDialog(
          context: context,
          transport: _RecordingTransport(),
          scopeId: 'space-1',
          scopeName: 'ops',
        ),
      );
      await tester.pump(const Duration(milliseconds: 300));

      expect(tester.takeException(), isNull);
      expect(find.text('Super Admin'), findsOneWidget);
      expect(find.text('You'), findsOneWidget);
    },
  );
}
