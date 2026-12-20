/// Lifecycle owner for a drawer form's disposable state.
///
/// `ResponsiveDrawer.show`'s `onClose` runs when the route pops, before the
/// exit animation ends, so disposing a form there leaves its text fields
/// building against a disposed controller (the dialog then leaves the app on
/// the framework error screen). This widget disposes after the drawer subtree
/// has actually left the tree.
library;

import 'package:flutter/widgets.dart';

/// Calls [onDispose] once, when [child]'s subtree is unmounted.
class DisposeOnUnmount extends StatefulWidget {
  /// Creates the lifecycle wrapper around [child].
  const DisposeOnUnmount({
    required this.onDispose,
    required this.child,
    super.key,
  });

  /// Releases the form (controllers, notifiers); runs after unmount.
  final VoidCallback onDispose;

  /// The drawer content that listens to the disposable state.
  final Widget child;

  @override
  State<DisposeOnUnmount> createState() => _DisposeOnUnmountState();
}

class _DisposeOnUnmountState extends State<DisposeOnUnmount> {
  @override
  Widget build(BuildContext context) => widget.child;

  @override
  void dispose() {
    widget.onDispose();
    super.dispose();
  }
}
