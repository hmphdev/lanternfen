import 'package:flutter/material.dart';

import 'route_choice.dart';

typedef GuideSettings = ({String key, String model});

class GuideSetup extends StatefulWidget {
  const GuideSetup({super.key, required this.model});

  final String model;

  @override
  State<GuideSetup> createState() => _GuideSetupState();
}

class _GuideSetupState extends State<GuideSetup> {
  final _form = GlobalKey<FormState>();
  final _key = TextEditingController();
  late final _model = TextEditingController(text: widget.model);

  @override
  void dispose() {
    _key.dispose();
    _model.dispose();
    super.dispose();
  }

  void _submit() {
    if (!_form.currentState!.validate()) return;
    Navigator.pop(context, (key: _key.text.trim(), model: _model.text.trim()));
  }

  @override
  Widget build(BuildContext context) => AlertDialog(
    title: const Text('Connect the Surplus guide'),
    scrollable: true,
    content: Form(
      key: _form,
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          const Text(
            'Enter your own Surplus API key. It stays in memory until you quit the app. Each crossing uses your Surplus balance.',
          ),
          const SizedBox(height: 12),
          TextFormField(
            controller: _key,
            decoration: const InputDecoration(labelText: 'Surplus API key'),
            obscureText: true,
            enableSuggestions: false,
            autocorrect: false,
            validator: (value) {
              if (!RegExp(
                r'^inf_[A-Za-z0-9_-]{1,508}$',
              ).hasMatch(value?.trim() ?? '')) {
                return 'Enter a Surplus buyer key (inf_…).';
              }
              return null;
            },
          ),
          TextFormField(
            controller: _model,
            decoration: const InputDecoration(
              labelText: 'Model',
              hintText: defaultSurplusModel,
            ),
            enableSuggestions: false,
            autocorrect: false,
            onFieldSubmitted: (_) => _submit(),
            validator: (value) =>
                RegExp(
                  r'^[A-Za-z0-9_.:/~-]{1,160}$',
                ).hasMatch(value?.trim() ?? '')
                ? null
                : 'Enter a valid Surplus model ID.',
          ),
        ],
      ),
    ),
    actions: [
      TextButton(
        onPressed: () => Navigator.pop(context),
        child: const Text('Cancel'),
      ),
      FilledButton(
        onPressed: _submit,
        child: const Text('Use for this session'),
      ),
    ],
  );
}
