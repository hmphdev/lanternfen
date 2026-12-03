import 'package:flutter/material.dart';

import 'gm_provider.dart';

class GmSetup extends StatefulWidget {
  const GmSetup({super.key, this.settings});

  final GmSettings? settings;

  @override
  State<GmSetup> createState() => _GmSetupState();
}

class _GmSetupState extends State<GmSetup> {
  final _form = GlobalKey<FormState>();
  late final _endpoint = TextEditingController(
    text: widget.settings?.endpoint.toString() ?? openAiBaseUrl,
  );
  late final _model = TextEditingController(text: widget.settings?.model ?? '');
  final _key = TextEditingController();

  @override
  void dispose() {
    _endpoint.dispose();
    _model.dispose();
    _key.dispose();
    super.dispose();
  }

  void _submit() {
    if (!_form.currentState!.validate()) return;
    Navigator.pop(
      context,
      GmSettings(
        endpoint: chatCompletionsEndpoint(_endpoint.text.trim())!,
        model: _model.text.trim(),
        key: _key.text.trim(),
      ),
    );
  }

  @override
  Widget build(BuildContext context) => AlertDialog(
    title: const Text('Game master settings'),
    scrollable: true,
    content: Form(
      key: _form,
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          const Text(
            'Use a trusted OpenAI-compatible provider that supports tools. '
            'The key is only kept for this app session.',
          ),
          TextFormField(
            controller: _endpoint,
            decoration: const InputDecoration(labelText: 'HTTPS API base URL'),
            keyboardType: TextInputType.url,
            autocorrect: false,
            enableSuggestions: false,
            validator: (value) =>
                chatCompletionsEndpoint(value?.trim() ?? '') == null
                ? 'Enter a valid HTTPS API URL.'
                : null,
          ),
          TextFormField(
            controller: _model,
            decoration: const InputDecoration(labelText: 'Model ID'),
            autocorrect: false,
            enableSuggestions: false,
            validator: (value) =>
                !RegExp(r'^[!-~]{1,200}$').hasMatch(value?.trim() ?? '')
                ? 'Enter the provider’s model ID.'
                : null,
          ),
          TextFormField(
            controller: _key,
            decoration: const InputDecoration(labelText: 'API key'),
            obscureText: true,
            autocorrect: false,
            enableSuggestions: false,
            onFieldSubmitted: (_) => _submit(),
            validator: (value) =>
                !RegExp(r'^[!-~]{1,512}$').hasMatch(value?.trim() ?? '')
                ? 'Enter a valid API key.'
                : null,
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
