/// RoomRail widget tests (issue #29: truncated room/space names must stay
/// distinguishable).
///
/// Pumps the rail standalone (the chat_shell_test harness shape: injected
/// RailCubit/MembersCubit plus an inert SessionCubit double, no FFI) with a
/// synthetic catalog of long names sharing one visible prefix. Proves: rows
/// stay overflow-free at the 280px rail contract, a 200px host and 2.0x
/// text scale while every affordance stays hittable; each row's FULL name is
/// carried by exactly ONE semantics node (no double announcement); hover
/// (mouse) and long press (touch) reveal the full name through a Material
/// tooltip for space, nested-room and standalone-room rows; and revealing a
/// name never selects, opens a dialog or publishes a command.
///
/// Glyph-size contract (#29): every rail icon shrinks to 18px on the
/// scaffold's compact (mobile) platform and stays 24px elsewhere, while
/// every pressable keeps its 48px minimum hit area.
library;

import 'dart:ui' show PointerDeviceKind;

import 'package:flutter/foundation.dart'
    show TargetPlatform, debugDefaultTargetPlatformOverride;
import 'package:flutter/material.dart';
import 'package:flutter/semantics.dart';
import 'package:flutter_bloc/flutter_bloc.dart';
import 'package:flutter_test/flutter_test.dart';

import 'package:flutter_app/cubits/members_cubit.dart';
import 'package:flutter_app/cubits/rail_cubit.dart';
import 'package:flutter_app/cubits/session_cubit.dart';
import 'package:flutter_app/generated/proto/gcs_chat.pb.dart';
import 'package:flutter_app/shell/room_rail.dart';
import 'package:flutter_app/theme/gcs_theme.dart';
import 'package:frontend_scaffold/components/bottom_drawer/bottom_drawer.dart';
import 'package:frontend_scaffold/components/bottom_drawer/responsive_drawer.dart';
import 'package:frontend_scaffold/components/scaffold_pressable.dart';

/// Space name fixture: same visible prefix as [_kSpaceApac] once the 280px
/// rail ellipsizes it.
const String _kSpaceEmea = 'Quarterly research planning space - EMEA';

/// Space name fixture sharing [_kSpaceEmea]'s visible prefix.
const String _kSpaceApac = 'Quarterly research planning space - APAC';

/// Nested room fixture under [_kSpaceEmea].
const String _kRoomEmea = 'Quarterly research planning room - EMEA focus';

/// Nested room fixture under [_kSpaceApac].
const String _kRoomApac = 'Quarterly research planning room - APAC sync';

/// Joined standalone room fixture.
const String _kRoomSolo1 = 'Quarterly research planning room - global standup';

/// Catalog-but-not-joined standalone room fixture (dimmed row, T-02-11).
const String _kRoomSolo2 = 'Quarterly research planning room - global review';

/// Inert [SessionCubit] recording every published command so tests can
/// assert that revealing a name never reaches the transport seam.
class _RecordingSessionCubit extends SessionCubit {
  /// Creates an inert session (no bindings -> no FFI).
  _RecordingSessionCubit() : super();

  /// Every command handed to the transport seam, in order.
  final List<GcsCommand> commands = <GcsCommand>[];

  @override
  bool publishCommand(GcsCommand command) {
    commands.add(command);
    // Mirrors the inert (no-bindings) session: nothing is accepted.
    return false;
  }
}

/// [_RecordingSessionCubit] that ACCEPTS every command: the approve-tap
/// tests assert the published command without walking the refusal toast's
/// timer (a pending toast timer fails the fake-clock binding).
class _AcceptingSessionCubit extends _RecordingSessionCubit {
  @override
  bool publishCommand(GcsCommand command) {
    super.publishCommand(command);
    return true;
  }
}

/// Wait-condition template (never a sleep): pumps 16ms fake-clock frames
/// until [condition] holds, bounded by [maxFrames] (cubit emits travel
/// through an async broadcast controller before the widget rebuilds).
Future<void> _pumpUntil(
  WidgetTester tester,
  bool Function() condition, {
  int maxFrames = 20,
}) async {
  for (int i = 0; i < maxFrames && !condition(); i++) {
    await tester.pump(const Duration(milliseconds: 16));
  }
}

/// Pushes the synthetic long-name catalog: two spaces (one nested room
/// each) plus two standalone rooms, all but [_kRoomSolo2] joined.
void _pushCatalog(RailCubit rail) {
  rail.setTree(
    <SpaceRecord>[
      SpaceRecord()
        ..id = 'space-emea'
        ..name = _kSpaceEmea
        ..isPublic = true,
      SpaceRecord()
        ..id = 'space-apac'
        ..name = _kSpaceApac
        ..isPublic = true,
    ],
    <RoomRecord>[
      RoomRecord()
        ..id = 'room-emea'
        ..name = _kRoomEmea
        ..parentSpaceId = 'space-emea',
      RoomRecord()
        ..id = 'room-apac'
        ..name = _kRoomApac
        ..parentSpaceId = 'space-apac',
      RoomRecord()
        ..id = 'room-solo-1'
        ..name = _kRoomSolo1,
      RoomRecord()
        ..id = 'room-solo-2'
        ..name = _kRoomSolo2,
    ],
  );
  rail.setRooms(<String>[
    'gcs/chat/room-emea',
    'gcs/chat/room-apac',
    'gcs/chat/room-solo-1',
  ]);
}

/// Pushes the viewer's Admin roster onto both fixture spaces (D-08): every
/// space node renders its full affordance set -- members, delete, edit and
/// new-room -- which is the width case the 280px rail must survive (#29).
void _pushOwnerRosters(MembersCubit members) {
  for (final String scopeId in <String>['space-emea', 'space-apac']) {
    members.setMembers(scopeId, <MemberRecord>[
      MemberRecord()
        ..address = '0xme'
        ..role = Role.ROLE_ADMIN,
    ], '0xme');
  }
}

/// Pushes one public space carrying a dormant deletion (D-07: pendingAction
/// set, approvedBy empty) with one nested room, all joined.
void _pushPendingDeletionCatalog(RailCubit rail) {
  rail.setTree(
    <SpaceRecord>[
      SpaceRecord()
        ..id = 'space-emea'
        ..name = _kSpaceEmea
        ..isPublic = true
        ..pendingAction = PendingAction.PENDING_ACTION_DELETE
        ..approvedBy = '',
    ],
    <RoomRecord>[
      RoomRecord()
        ..id = 'room-emea'
        ..name = _kRoomEmea
        ..parentSpaceId = 'space-emea',
    ],
  );
  rail.setRooms(<String>['gcs/chat/room-emea']);
}

/// Pumps the rail at [width] and [textScaler] with the given cubits.
Future<void> _pumpRail(
  WidgetTester tester, {
  required RailCubit rail,
  required MembersCubit members,
  required _RecordingSessionCubit session,
  double width = RoomRail.kWidth,
  TextScaler textScaler = TextScaler.noScaling,
}) async {
  await tester.pumpWidget(
    MaterialApp(
      theme: GcsTheme.light,
      builder: (BuildContext context, Widget? child) {
        return MediaQuery(
          data: MediaQuery.of(context).copyWith(textScaler: textScaler),
          child: child!,
        );
      },
      home: Scaffold(
        body: MultiBlocProvider(
          providers: [
            BlocProvider<RailCubit>.value(value: rail),
            BlocProvider<MembersCubit>.value(value: members),
            BlocProvider<SessionCubit>.value(value: session),
          ],
          child: Center(
            child: SizedBox(width: width, child: const RoomRail()),
          ),
        ),
      ),
    ),
  );
  _pushCatalog(rail);
  await tester.pump();
}

/// How often [name] appears as an exact newline-delimited segment of a
/// semantics label in [node]'s subtree. The framework merges the standalone
/// row label with its members affordance ("NAME\nView members of NAME"), so
/// a name can ride inside a combined label; segment counting sees both shapes.
int _labelSegmentCount(SemanticsNode node, String name) {
  int count = 0;
  void visit(SemanticsNode current) {
    count += current.label.split('\n').where((String s) => s == name).length;
    current.visitChildren((SemanticsNode child) {
      visit(child);
      return true;
    });
  }

  visit(node);
  return count;
}

/// Asserts every rail affordance renders and is hit-testable at its center.
void _expectAffordancesHittable() {
  // Members affordance: one per space node and per standalone row (the
  // affordance set is role-gated, not join-gated -- dimmed rows keep it).
  // Only three are pointer-reachable: the unjoined standalone row is wrapped
  // in ScaffoldDisabledOverlay's IgnorePointer (T-02-11).
  expect(find.byIcon(Icons.group_outlined), findsNWidgets(4));
  expect(find.byIcon(Icons.group_outlined).hitTestable(), findsNWidgets(3));
  // Edit and new-room affordances live on space nodes only; Icons.add also
  // backs the toolbar create button.
  expect(find.byIcon(Icons.edit_outlined), findsNWidgets(2));
  expect(find.byIcon(Icons.edit_outlined).hitTestable(), findsNWidgets(2));
  expect(find.byIcon(Icons.add), findsNWidgets(3));
  expect(find.byIcon(Icons.add).hitTestable(), findsNWidgets(3));
}

/// Asserts every rail icon carries [expectedSize] (#29 glyph-size rule).
/// The fixture renders 16 icons: header add + join, 2 chevrons, 4 members,
/// 2 edit, 2 space new-room adds and 4 chat bubbles -- a different count
/// means a new Icon skipped the rule.
void _expectRailIconSize(WidgetTester tester, double expectedSize) {
  final Finder iconFinder = find.descendant(
    of: find.byType(RoomRail),
    matching: find.byType(Icon),
  );
  expect(iconFinder, findsNWidgets(16));
  for (final Icon icon in tester.widgetList<Icon>(iconFinder)) {
    expect(icon.size, expectedSize, reason: 'glyph ${icon.icon}');
  }
}

/// Every pressable in the rail subtree (header affordances, row pressables,
/// node affordances).
Finder _railPressables() => find.descendant(
  of: find.byType(RoomRail),
  matching: find.byType(ScaffoldPressable),
);

/// Asserts every pressable in [pressables] clears the 48px minimum hit area
/// (ScaffoldPressable's internal ScaffoldTouchTarget).
void _expectPressablesAtLeast48(WidgetTester tester, Finder pressables) {
  for (int i = 0; i < pressables.evaluate().length; i++) {
    final Size hitArea = tester.getSize(pressables.at(i));
    expect(hitArea.width, greaterThanOrEqualTo(48.0), reason: 'pressable #$i');
    expect(hitArea.height, greaterThanOrEqualTo(48.0), reason: 'pressable #$i');
  }
}

/// Asserts every rail pressable still clears the 48px minimum hit area
/// (ScaffoldPressable's internal ScaffoldTouchTarget) -- the compact glyph
/// shrink must never shrink the target. The fixture renders 16 pressables:
/// the two header affordances, 6 row pressables and 8 node affordances.
void _expectHitAreasAtLeast48(WidgetTester tester) {
  final Finder pressables = _railPressables();
  expect(pressables, findsNWidgets(16));
  _expectPressablesAtLeast48(tester, pressables);
}

void main() {
  testWidgets(
    'long same-prefix names stay overflow-free at 280px and a 200px host',
    (WidgetTester tester) async {
      for (final double width in <double>[RoomRail.kWidth, 200]) {
        final RailCubit rail = RailCubit();
        final MembersCubit members = MembersCubit();
        final _RecordingSessionCubit session = _RecordingSessionCubit();
        addTearDown(members.close);
        addTearDown(session.close);
        addTearDown(rail.close);

        await _pumpRail(
          tester,
          rail: rail,
          members: members,
          session: session,
          width: width,
        );

        // All six rows render their full-name Text (visual truncation does
        // not change the widget's data).
        for (final String name in <String>[
          _kSpaceEmea,
          _kSpaceApac,
          _kRoomEmea,
          _kRoomApac,
          _kRoomSolo1,
          _kRoomSolo2,
        ]) {
          expect(find.text(name), findsOneWidget, reason: name);
        }
        // find.text matches a zero-width Text too: the real app showed no
        // space name at all because the affordances left it 0px (#29).
        for (final String space in <String>[_kSpaceEmea, _kSpaceApac]) {
          expect(
            tester.getSize(find.text(space)).width,
            greaterThan(80.0),
            reason: '$space at width $width',
          );
        }
        expect(tester.takeException(), isNull, reason: 'width $width');
        _expectAffordancesHittable();
      }
    },
  );

  testWidgets('2.0x text scale keeps rows overflow-free', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(
      tester,
      rail: rail,
      members: members,
      session: session,
      textScaler: TextScaler.linear(2.0),
    );

    expect(tester.takeException(), isNull);
    _expectAffordancesHittable();
  });

  testWidgets('each row announces its full name exactly once', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);

    final SemanticsHandle handle = tester.ensureSemantics();
    final SemanticsNode root = tester.getSemantics(find.byType(RoomRail));
    for (final String name in <String>[
      _kSpaceEmea,
      _kSpaceApac,
      _kRoomEmea,
      _kRoomApac,
      _kRoomSolo1,
      _kRoomSolo2,
    ]) {
      // Announced exactly once: not zero (never truncated for screen
      // readers), not two (no double announcement from the name sitting on
      // both the pressable and its text child, as on the pre-fix space rows).
      expect(_labelSegmentCount(root, name), 1, reason: name);
    }
    // Affordance labels are unchanged by the name reveal. The standalone
    // row's members label lives inside the framework-merged row label, so
    // match it by pattern (bySemanticsLabel's guidance for combined labels)
    // rather than string equality.
    expect(
      find.bySemanticsLabel('View members of $_kSpaceEmea'),
      findsOneWidget,
    );
    expect(find.bySemanticsLabel('Edit space $_kSpaceApac'), findsOneWidget);
    expect(find.bySemanticsLabel('New room in $_kSpaceEmea'), findsOneWidget);
    expect(
      find.bySemanticsLabel(
        RegExp('View members of ${RegExp.escape(_kRoomSolo1)}'),
      ),
      findsOneWidget,
    );
    handle.dispose();
  });

  testWidgets('mouse hover reveals the full name in a tooltip', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);

    final TestGesture mouse = await tester.createGesture(
      kind: PointerDeviceKind.mouse,
    );
    await mouse.addPointer(location: Offset.zero);
    addTearDown(mouse.removePointer);
    await tester.pump();

    for (final String name in <String>[_kSpaceEmea, _kRoomApac, _kRoomSolo1]) {
      await mouse.moveTo(tester.getCenter(find.text(name)));
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 300));
      // Row Text + tooltip bubble both carry the exact full name.
      expect(find.text(name), findsNWidgets(2), reason: name);
    }

    // Revealing a name selects nothing, opens nothing, publishes nothing.
    expect(rail.state.activeRoom, isNull);
    expect(find.byType(ResponsiveDrawer), findsNothing);
    expect(session.commands, isEmpty);
  });

  testWidgets('touch long press reveals the full name in a tooltip', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);

    for (final String name in <String>[_kSpaceApac, _kRoomEmea, _kRoomSolo1]) {
      await tester.longPress(find.text(name));
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 300));
      expect(find.text(name), findsNWidgets(2), reason: name);
      // Dismiss before the next reveal. Use the tooltip's tap-anywhere
      // dismissal, not its 1500ms auto-dismiss timer: under fake-async, a
      // frame pumped between pointer-up and that timer leaves the fade-out
      // mid-flight (continuous vsync on a real display finishes it fine).
      await tester.tapAt(const Offset(50, 300));
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 300));
      expect(find.text(name), findsOneWidget, reason: name);
    }

    // The space long press neither collapsed the node (rooms still listed)...
    expect(find.text(_kRoomApac), findsOneWidget);
    // ...nor selected, opened or published anything.
    expect(rail.state.activeRoom, isNull);
    expect(find.byType(ResponsiveDrawer), findsNothing);
    expect(session.commands, isEmpty);
  });

  testWidgets('tap selects the right room; revealing a name changes nothing', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);

    await tester.tap(find.text(_kRoomEmea));
    await _pumpUntil(tester, () => rail.state.activeRoom != null);
    expect(rail.state.activeRoom, 'gcs/chat/room-emea');

    // Hover reveal must not move the selection.
    final TestGesture mouse = await tester.createGesture(
      kind: PointerDeviceKind.mouse,
    );
    await mouse.addPointer(location: Offset.zero);
    addTearDown(mouse.removePointer);
    await tester.pump();
    await mouse.moveTo(tester.getCenter(find.text(_kSpaceApac)));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.text(_kSpaceApac), findsNWidgets(2));
    await mouse.moveTo(Offset(1, 1));
    await tester.pump(const Duration(milliseconds: 300));
    expect(rail.state.activeRoom, 'gcs/chat/room-emea');

    // Long-press reveal must not move the selection either.
    await tester.longPress(find.text(_kRoomSolo1));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.text(_kRoomSolo1), findsNWidgets(2));
    expect(rail.state.activeRoom, 'gcs/chat/room-emea');
    expect(find.byType(ResponsiveDrawer), findsNothing);
    expect(session.commands, isEmpty);

    // Catalog-but-not-joined row stays a disabled pressable (T-02-11) and
    // tapping it selects nothing.
    final ScaffoldPressable soloRow = tester.widget<ScaffoldPressable>(
      find
          .ancestor(
            of: find.text(_kRoomSolo2),
            matching: find.byType(ScaffoldPressable),
          )
          .first,
    );
    expect(soloRow.disabled, isTrue);
    await tester.tap(find.text(_kRoomSolo2), warnIfMissed: false);
    await tester.pump();
    expect(rail.state.activeRoom, 'gcs/chat/room-emea');
  });

  testWidgets('compact platform shrinks glyphs to 18; hit areas stay 48px', (
    WidgetTester tester,
  ) async {
    // 390x844 phone viewport. The binding runs kIsWeb false on the default
    // android platform, so ScaffoldBreakpoints.getPlatform resolves mobile
    // regardless of width.
    tester.view.devicePixelRatio = 1.0;
    tester.view.physicalSize = const Size(390, 844);
    addTearDown(tester.view.reset);

    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    // Phone width at 2.0x text: the row must still lay out, no overflow.
    await _pumpRail(
      tester,
      rail: rail,
      members: members,
      session: session,
      width: 390,
      textScaler: TextScaler.linear(2.0),
    );
    expect(tester.takeException(), isNull);

    _expectRailIconSize(tester, 18.0);
    _expectHitAreasAtLeast48(tester);

    // Smaller glyphs changed no behavior: a header affordance still opens
    // its dialog. Re-pumped at 1x text because the dialog's own footer does
    // not fit a 390px sheet under 2.0x text (pre-existing, unrelated to
    // glyph size).
    await _pumpRail(tester, rail: rail, members: members, session: session);
    await tester.tap(find.byIcon(Icons.person_add_outlined));
    await tester.pump();
    // ResponsiveDrawer.show never mounts its own type: at this width it
    // opens the sheet form, whose content widget is a BottomDrawer.
    expect(find.byType(BottomDrawer), findsOneWidget);
  });

  testWidgets('desktop platform keeps 24px glyphs and 48px hit areas', (
    WidgetTester tester,
  ) async {
    // kIsWeb false -> getPlatform follows the host platform; the override
    // forces the desktop arm without playing width games. Reset inside the
    // body: this binding verifies foundation vars before tearDowns run.
    debugDefaultTargetPlatformOverride = TargetPlatform.macOS;
    addTearDown(() => debugDefaultTargetPlatformOverride = null);

    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);

    _expectRailIconSize(tester, 24.0);
    _expectHitAreasAtLeast48(tester);
    debugDefaultTargetPlatformOverride = null;
  });

  testWidgets('owner space node keeps its name with all four affordances', (
    WidgetTester tester,
  ) async {
    // The real-app finding (#29): once the viewer's role admits all four
    // space affordances (members + delete + edit + new-room), the name must
    // keep a readable share of the row at every host width.
    for (final double width in <double>[RoomRail.kWidth, 200]) {
      final RailCubit rail = RailCubit();
      final MembersCubit members = MembersCubit();
      final _RecordingSessionCubit session = _RecordingSessionCubit();
      addTearDown(members.close);
      addTearDown(session.close);
      addTearDown(rail.close);

      await _pumpRail(
        tester,
        rail: rail,
        members: members,
        session: session,
        width: width,
      );
      _pushOwnerRosters(members);
      await tester.pump();

      // Full owner affordance set on both space nodes (D-08), still
      // hit-testable at their centers.
      expect(find.byIcon(Icons.delete_outline), findsNWidgets(2));
      expect(
        find.byIcon(Icons.delete_outline).hitTestable(),
        findsNWidgets(2),
        reason: 'width $width',
      );
      expect(tester.takeException(), isNull, reason: 'width $width');

      // The name is laid out with a real share of the row: at least 100px
      // at the 280px rail contract, never zero at a 200px host.
      final Size nameSize = tester.getSize(find.text(_kSpaceEmea));
      expect(
        nameSize.width,
        width == RoomRail.kWidth ? greaterThanOrEqualTo(100.0) : greaterThan(0),
        reason: 'width $width',
      );
    }
  });

  testWidgets('2.0x text keeps owner space rows overflow-free and named', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(
      tester,
      rail: rail,
      members: members,
      session: session,
      textScaler: TextScaler.linear(2.0),
    );
    _pushOwnerRosters(members);
    await tester.pump();

    expect(tester.takeException(), isNull);
    expect(tester.getSize(find.text(_kSpaceEmea)).width, greaterThan(0));
    expect(
      tester.getSize(find.text(_kSpaceEmea)).width,
      greaterThanOrEqualTo(100.0),
    );
    _expectPressablesAtLeast48(tester, _railPressables());
  });

  testWidgets('owner space name and affordance labels stay reachable', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);
    _pushOwnerRosters(members);
    await tester.pump();

    // The role-gated delete affordance keeps its accessible name (WCAG 4.1.2)
    // and the name still announces exactly once beside the wider set.
    final SemanticsHandle handle = tester.ensureSemantics();
    expect(find.bySemanticsLabel('Delete $_kSpaceEmea'), findsOneWidget);
    expect(
      _labelSegmentCount(
        tester.getSemantics(find.byType(RoomRail)),
        _kSpaceEmea,
      ),
      1,
    );
    handle.dispose();

    // Hover still reveals the full name through the tooltip.
    final TestGesture mouse = await tester.createGesture(
      kind: PointerDeviceKind.mouse,
    );
    await mouse.addPointer(location: Offset.zero);
    addTearDown(mouse.removePointer);
    await tester.pump();
    await mouse.moveTo(tester.getCenter(find.text(_kSpaceEmea)));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    expect(find.text(_kSpaceEmea), findsNWidgets(2));
  });

  testWidgets('owner affordance taps never toggle the space; name taps do', (
    WidgetTester tester,
  ) async {
    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(tester, rail: rail, members: members, session: session);
    _pushOwnerRosters(members);
    await tester.pump();

    // Tapping the name row toggles the node: rooms hide, then return.
    await tester.tap(find.text(_kSpaceEmea));
    await tester.pump();
    expect(find.text(_kRoomEmea), findsNothing);
    await tester.tap(find.text(_kSpaceEmea));
    await tester.pump();
    expect(find.text(_kRoomEmea), findsOneWidget);

    // Tapping an affordance opens its dialog and never toggles the node.
    await tester.tap(find.byIcon(Icons.group_outlined).first);
    await tester.pump();
    expect(find.text('Members of $_kSpaceEmea'), findsOneWidget);
    expect(find.text(_kRoomEmea), findsOneWidget);
  });

  testWidgets('super-admin pending-deletion space keeps its name and approve', (
    WidgetTester tester,
  ) async {
    for (final double width in <double>[RoomRail.kWidth, 200]) {
      final RailCubit rail = RailCubit();
      final MembersCubit members = MembersCubit();
      final _AcceptingSessionCubit session = _AcceptingSessionCubit();
      addTearDown(members.close);
      addTearDown(session.close);
      addTearDown(rail.close);

      await _pumpRail(
        tester,
        rail: rail,
        members: members,
        session: session,
        width: width,
      );
      _pushPendingDeletionCatalog(rail);
      members.setMembers('space-emea', <MemberRecord>[
        MemberRecord()
          ..address = '0xme'
          ..role = Role.ROLE_SUPER_ADMIN,
      ], '0xme');
      await tester.pump();

      // The node starts expanded: the nested room is listed.
      expect(find.text(_kRoomEmea), findsOneWidget, reason: 'width $width');

      // D-07 gating while a deletion is dormant: approve replaces delete, so
      // the node shows members + approve + edit + new-room, plus the badge.
      expect(find.byIcon(Icons.delete_outline), findsNothing);
      expect(find.byIcon(Icons.check_circle_outline), findsOneWidget);
      expect(find.text(kPendingDeletionLabel), findsOneWidget);
      expect(tester.takeException(), isNull, reason: 'width $width');

      final Size nameSize = tester.getSize(find.text(_kSpaceEmea));
      expect(
        nameSize.width,
        width == RoomRail.kWidth ? greaterThanOrEqualTo(100.0) : greaterThan(0),
        reason: 'width $width',
      );

      // The immediate approve affordance publishes and never toggles.
      await tester.tap(find.byIcon(Icons.check_circle_outline));
      await tester.pump();
      expect(session.commands, hasLength(1));
      expect(session.commands.single.approve.scopeId, 'space-emea');
      expect(find.text(_kRoomEmea), findsOneWidget);

      // The name row still toggles.
      await tester.tap(find.text(_kSpaceEmea));
      await tester.pump();
      expect(find.text(_kRoomEmea), findsNothing);
      // Re-expand: the loop's next width reuses this element tree, whose
      // expansion map is view-local state.
      await tester.tap(find.text(_kSpaceEmea));
      await tester.pump();
      expect(find.text(_kRoomEmea), findsOneWidget);
    }
  });

  testWidgets('mobile 390px owner rows stay overflow-free and named', (
    WidgetTester tester,
  ) async {
    tester.view.devicePixelRatio = 1.0;
    tester.view.physicalSize = const Size(390, 844);
    addTearDown(tester.view.reset);

    final RailCubit rail = RailCubit();
    final MembersCubit members = MembersCubit();
    final _RecordingSessionCubit session = _RecordingSessionCubit();
    addTearDown(members.close);
    addTearDown(session.close);
    addTearDown(rail.close);

    await _pumpRail(
      tester,
      rail: rail,
      members: members,
      session: session,
      width: 390,
      textScaler: TextScaler.linear(2.0),
    );
    _pushOwnerRosters(members);
    await tester.pump();

    expect(tester.takeException(), isNull);
    expect(tester.getSize(find.text(_kSpaceEmea)).width, greaterThan(0));
    expect(
      tester.getSize(find.text(_kSpaceEmea)).width,
      greaterThanOrEqualTo(100.0),
    );
    _expectPressablesAtLeast48(tester, _railPressables());
  });
}
