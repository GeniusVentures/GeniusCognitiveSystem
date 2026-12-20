/// GCSChat -- the GCS chat app shell (D-11/D-23).
///
/// The shell is a three-region layout: left [RoomRail] (D-21), center
/// [ChatMessageFlow] bound to [MessageFlowCubit]'s pushed
/// `List<ChatFlowItem>`, and a bottom composer row inside the center column
/// (the composer never sits under the rail). Every non-mobile platform
/// keeps the permanent side-by-side arrangement: a plain `Row` + `Expanded`
/// center region. Mobile (the scaffold's own platform notion,
/// [ScaffoldBreakpoints.getPlatform] -- still no hand-rolled responsive
/// breakpoints) gives the chat pane the full width and moves the rail into
/// a modal `Drawer` of [RoomRail.kWidth] opened from an app-bar menu
/// button; picking a room closes the drawer again. The shell synthesizes no
/// message content (D-04): everything rendered arrives as pushed FFI events
/// routed through the cubits below.
library;

import 'dart:async' show Future, unawaited;

import 'package:flutter/material.dart';
import 'package:flutter_bloc/flutter_bloc.dart';
import 'package:frontend_scaffold/components/scaffold_composer.dart';
import 'package:frontend_scaffold/components/scaffold_pressable.dart';
import 'package:frontend_scaffold/components/scaffold_surface.dart';
import 'package:frontend_scaffold/components/toast/toast_manager.dart';
import 'package:frontend_scaffold/theme/scaffold_colors.dart';
import 'package:frontend_scaffold/theme/scaffold_dimens.dart';
import 'package:frontend_scaffold/theme/scaffold_theme.dart';
import 'package:frontend_scaffold/utils/breakpoints.dart';

import '../cubits/composer_cubit.dart';
import '../cubits/members_cubit.dart';
import '../cubits/message_flow_cubit.dart';
import '../cubits/rail_cubit.dart';
import '../cubits/session_cubit.dart';
import '../generated/chat/chat_message_flow.dart';
import 'room_rail.dart';

/// Error-toast title for a failed message send (D-07 transport-error surface,
/// UI-SPEC copy verbatim).
const String kSendFailedToastTitle = 'Send failed';

/// Error-toast body for a failed message send (D-07, UI-SPEC copy verbatim).
const String kSendFailedToastMessage = 'Message not sent. Try again.';

/// The app root shell (D-23): rail + flow + composer, themed by the host
/// `MaterialApp` (D-12/D-22 -- see `lib/theme/gcs_theme.dart`).
///
/// Cubits may be injected (tests drive the shell with fakes, no FFI); every
/// null cubit is created and owned by the shell and disposed with it. The
/// default [SessionCubit] opens the real FFI session when the environment
/// provides the shared library, otherwise the shell renders inert (composer
/// disabled until readiness is pushed).
class GCSChat extends StatefulWidget {
  /// Creates a [GCSChat].
  const GCSChat({
    super.key,
    this.dbPath,
    this.sessionCubit,
    this.railCubit,
    this.membersCubit,
    this.messageFlowCubit,
    this.composerCubit,
  });

  /// Session database path for the default session (per-user `data/KEY`
  /// derived in `main.dart`); ignored when [sessionCubit] is injected.
  final String? dbPath;

  /// Session cubit owning the FFI handle lifecycle (D-05/D-26); null -> the
  /// shell creates one via [SessionCubit.openDefault].
  final SessionCubit? sessionCubit;

  /// Room rail cubit; null -> the shell owns one.
  final RailCubit? railCubit;

  /// Membership roster cubit (D-04/D-08); null -> the shell owns one. The
  /// session dispatches pushed `MemberList` events into it, and the rail's
  /// viewer-role gate plus the members dialog read its per-scope rosters.
  final MembersCubit? membersCubit;

  /// Message flow cubit; null -> the shell owns one.
  final MessageFlowCubit? messageFlowCubit;

  /// Composer cubit; null -> the shell owns one wired to the session
  /// transport and the rail selection.
  final ComposerCubit? composerCubit;

  @override
  State<GCSChat> createState() => _GCSChatState();
}

class _GCSChatState extends State<GCSChat> {
  /// Reaches the shell [Scaffold]: the mobile menu button opens the drawer
  /// and the selection listener below closes it through this key.
  final GlobalKey<ScaffoldState> _scaffoldKey = GlobalKey<ScaffoldState>();

  late final SessionCubit _sessionCubit;
  late final RailCubit _railCubit;
  late final MembersCubit _membersCubit;
  late final MessageFlowCubit _messageFlowCubit;
  late final ComposerCubit _composerCubit;
  late final bool _ownsSessionCubit;
  late final bool _ownsRailCubit;
  late final bool _ownsMembersCubit;
  late final bool _ownsMessageFlowCubit;
  late final bool _ownsComposerCubit;

  @override
  void initState() {
    super.initState();
    _ownsSessionCubit = widget.sessionCubit == null;
    _ownsRailCubit = widget.railCubit == null;
    _ownsMembersCubit = widget.membersCubit == null;
    _ownsMessageFlowCubit = widget.messageFlowCubit == null;
    _ownsComposerCubit = widget.composerCubit == null;
    _railCubit = widget.railCubit ?? RailCubit();
    _membersCubit = widget.membersCubit ?? MembersCubit();
    _messageFlowCubit = widget.messageFlowCubit ?? MessageFlowCubit();
    _sessionCubit =
        widget.sessionCubit ??
        SessionCubit.openDefault(
          dbPath: widget.dbPath,
          railCubit: _railCubit,
          membersCubit: _membersCubit,
          messageFlowCubit: _messageFlowCubit,
        );
    _composerCubit =
        widget.composerCubit ??
        ComposerCubit(transport: _sessionCubit, railCubit: _railCubit);
    _sessionCubit.start();
  }

  @override
  void dispose() {
    // Tear down only what the shell created; injected cubits (tests) outlive
    // the shell. Order: composer (uses the session transport) -> session
    // (closes the ReceivePort BEFORE the native shutdown) -> flow -> rail.
    // The close() calls still run synchronously in that order up to each
    // cubit's first await (SessionCubit._closeNativeOnce runs before any
    // await, so the native teardown ordering contract holds); their returned
    // futures are collected into ONE bounded future and explicitly not
    // awaited — dispose itself must stay synchronous (IN-08).
    unawaited(
      Future.wait(<Future<void>>[
        if (_ownsComposerCubit) _composerCubit.close(),
        if (_ownsSessionCubit) _sessionCubit.close(),
        if (_ownsMessageFlowCubit) _messageFlowCubit.close(),
        if (_ownsMembersCubit) _membersCubit.close(),
        if (_ownsRailCubit) _railCubit.close(),
      ]),
    );
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    // The shell's ONE platform decision: mobile swaps the permanent rail
    // for a drawer behind an app-bar menu button; every other layout keeps
    // the Row below unchanged. Derived only here -- the rail and the
    // composer never re-check the platform.
    final bool isMobile =
        ScaffoldBreakpoints.getPlatform(context) == Platforms.mobile;
    return MultiBlocProvider(
      providers: [
        BlocProvider<SessionCubit>.value(value: _sessionCubit),
        BlocProvider<RailCubit>.value(value: _railCubit),
        BlocProvider<MembersCubit>.value(value: _membersCubit),
        BlocProvider<MessageFlowCubit>.value(value: _messageFlowCubit),
        BlocProvider<ComposerCubit>.value(value: _composerCubit),
      ],
      // Selecting a room from the drawer's rail closes the drawer so the
      // chat pane is revealed. Re-picking the ALREADY-active room emits
      // nothing (RailCubit ignores redundant selections), so that tap
      // leaves the drawer open -- the scrim, back button and menu button
      // all still close/reopen it.
      child: BlocListener<RailCubit, RailState>(
        listenWhen: (RailState before, RailState after) =>
            before.activeRoom != after.activeRoom,
        listener: (BuildContext context, RailState state) {
          final ScaffoldState? scaffold = _scaffoldKey.currentState;
          if (scaffold != null && scaffold.isDrawerOpen) {
            scaffold.closeDrawer();
          }
        },
        child: Scaffold(
          key: _scaffoldKey,
          appBar: isMobile
              ? AppBar(
                  automaticallyImplyLeading: false,
                  // Tooltip doubles as the icon-only button's semantic label
                  // (WCAG 4.1.2).
                  leading: IconButton(
                    tooltip: 'Rooms',
                    icon: const Icon(Icons.menu),
                    onPressed: () => _scaffoldKey.currentState?.openDrawer(),
                  ),
                )
              : null,
          drawer: isMobile
              ? const Drawer(width: RoomRail.kWidth, child: RoomRail())
              : null,
          body: isMobile
              ? const _ChatPane()
              : Row(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: <Widget>[
                    const SizedBox(width: RoomRail.kWidth, child: RoomRail()),
                    VerticalDivider(
                      width: 1,
                      thickness: 1,
                      color: context.palette.borderSubtle,
                    ),
                    const Expanded(child: _ChatPane()),
                  ],
                ),
        ),
      ),
    );
  }

  /// The send-failure toast surfaces EXACTLY ONCE per failed send, from the
  /// synchronous `ComposerCubit.send()` false return in the composer bar /
  /// send button below (D-07). The pushed ERROR-state bubble minted by
  /// `Messaging::SendMessage`'s terminal-failure path and that false return
  /// are two surfaces of the SAME synchronous failure, so toasting from the
  /// flow listener as well produced a duplicate toast (review P2); the error
  /// bubble still renders its error chrome in the flow, and failures that
  /// never mint a bubble (no open session, boundary rejects) keep their
  /// toast through the same send() path.
}

/// The chat pane filling the shell's center: the pushed message flow above
/// the composer bar (the shell's center column, D-23). Identical in the
/// desktop Row and under the mobile app bar -- only the chrome around it
/// differs.
class _ChatPane extends StatelessWidget {
  /// Creates the chat pane.
  const _ChatPane();

  @override
  Widget build(BuildContext context) {
    return Column(
      children: <Widget>[
        Expanded(
          child: BlocBuilder<MessageFlowCubit, List<ChatFlowItem>>(
            builder: (BuildContext context, List<ChatFlowItem> items) {
              return ChatMessageFlow(items: items);
            },
          ),
        ),
        const _ComposerBar(),
      ],
    );
  }
}

/// The bottom composer row of the center column: the scaffold composer
/// surface with its send affordance (UI-SPEC composer contract lines).
///
/// The composer is disabled until the session readiness flag is pushed
/// (D-05); submission forwards the raw string into [ComposerCubit], which
/// publishes it as a codec-tagged `GcsCommand` (D-27/D-29).
class _ComposerBar extends StatelessWidget {
  /// Creates the composer bar.
  const _ComposerBar();

  @override
  Widget build(BuildContext context) {
    final ScaffoldDimens dimens = context.dimens;
    return BlocBuilder<SessionCubit, SessionState>(
      builder: (BuildContext context, SessionState session) {
        return BlocBuilder<ComposerCubit, ComposerState>(
          builder: (BuildContext context, ComposerState composer) {
            final String? activeRoom = composer.activeRoom;
            final String? activeRoomName = activeRoom == null
                ? null
                : (context.watch<RailCubit>().state.roomNameForTopic(
                        activeRoom,
                      ) ??
                      roomDisplayName(activeRoom));
            return Padding(
              padding: EdgeInsets.fromLTRB(
                dimens.space8,
                dimens.space6,
                dimens.space8,
                dimens.space6,
              ),
              child: ScaffoldComposer(
                // Session errors surface here (WR-03): without this the
                // user-visible behavior of every failure mode is identical
                // to a healthy-but-not-ready session.
                hintText: session.error != null
                    ? 'Session error: ${session.error}'
                    : (activeRoomName == null
                          ? 'Select a room to start messaging'
                          : 'Message #$activeRoomName'),
                disabled: !session.isReady,
                onSubmit: (String value) {
                  final ComposerCubit cubit = context.read<ComposerCubit>();
                  cubit.updateDraft(value);
                  if (!cubit.send()) {
                    showToast(
                      context,
                      kSendFailedToastMessage,
                      title: kSendFailedToastTitle,
                      type: ToastType.error,
                    );
                  }
                },
                actionRow: <Widget>[_SendButton(disabled: !session.isReady)],
              ),
            );
          },
        );
      },
    );
  }
}

/// The circular send affordance of the composer action row (UI-SPEC: fill
/// `lightGreenPrimary`, `Icons.send` tinted `ScaffoldColors.btnText`).
///
/// Submits the composer FIELD rather than the cubit draft directly: the
/// scaffold composer atom owns its `TextEditingController` internally (D-07,
/// no public controller/onChanged seam), so live keystrokes reach the cubit
/// only via the atom's `onSubmit`. Routing the icon tap through the focused
/// field's `TextInputAction.send` fires that same submit path — the typed
/// text is forwarded into [ComposerCubit] before sending and the field
/// clears. Falls back to sending the cubit-held draft when no composer field
/// holds focus (nothing typed this interaction).
class _SendButton extends StatelessWidget {
  /// Creates the send button.
  const _SendButton({required this.disabled});

  /// Icons.send glyph size; no icon-size step exists in [ScaffoldDimens], so
  /// the 40px circle keeps its own smaller-than-default glyph.
  static const double _sendIconSize = 18;

  /// Left inset countering Icons.send's left-weighted mass (tip right), so
  /// the glyph's visual centroid sits on the circle center.
  static const double _sendIconMassOffset = 4;

  /// Mirrors the composer's disabled state (session not ready).
  final bool disabled;

  @override
  Widget build(BuildContext context) {
    final ScaffoldDimens dimens = context.dimens;
    // 40px circular chat action (UI-SPEC circular-button size: minimum touch
    // target minus one space4 step); ScaffoldPressable lifts it to 48px hit
    // area via its internal touch target.
    final double size = dimens.minTouchTarget - dimens.space4;
    return ScaffoldPressable(
      disabled: disabled,
      semanticLabel: 'Send message',
      onPressed: () {
        final EditableTextState? editable = FocusManager
            .instance
            .primaryFocus
            ?.context
            ?.findAncestorStateOfType<EditableTextState>();
        if (editable != null) {
          editable.performAction(TextInputAction.send);
          return;
        }
        if (!context.read<ComposerCubit>().send()) {
          showToast(
            context,
            kSendFailedToastMessage,
            title: kSendFailedToastTitle,
            type: ToastType.error,
          );
        }
      },
      child: ScaffoldSurface(
        shape: BoxShape.circle,
        color: context.palette.lightGreenPrimary,
        child: SizedBox(
          width: size,
          height: size,
          child: Center(
            child: Padding(
              padding: const EdgeInsets.only(left: _sendIconMassOffset),
              child: const Icon(
                Icons.send,
                size: _sendIconSize,
                color: ScaffoldColors.btnText,
              ),
            ),
          ),
        ),
      ),
    );
  }
}
