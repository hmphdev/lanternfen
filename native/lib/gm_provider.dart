import 'dart:convert';
import 'dart:io';

import 'game_master.dart';

const openAiBaseUrl = 'https://api.openai.com/v1';
const surplusBaseUrl = 'https://api.surplusintelligence.ai/v1';

class GmSettings {
  const GmSettings({
    required this.endpoint,
    required this.key,
    required this.model,
  });

  final Uri endpoint;
  final String key;
  final String model;
}

Uri? chatCompletionsEndpoint(String baseUrl) {
  final base = Uri.tryParse(baseUrl);
  if (base == null ||
      base.scheme != 'https' ||
      base.host.isEmpty ||
      base.userInfo.isNotEmpty ||
      base.authority.contains('@') ||
      base.hasQuery ||
      base.hasFragment ||
      baseUrl.contains('\\')) {
    return null;
  }
  final path = base.path.replaceFirst(RegExp(r'/+$'), '');
  return base.replace(
    path: path.endsWith('/chat/completions') ? path : '$path/chat/completions',
  );
}

/// Direct OpenAI Chat Completions transport. It never follows redirects or
/// saves a credential, response, or transcript to disk.
class GmProvider {
  GmProvider(this.settings);

  final GmSettings settings;
  HttpClient? _client;
  bool _closed = false;

  void close() {
    _closed = true;
    _client?.close(force: true);
    _client = null;
  }

  Future<Map<String, dynamic>> complete(Map<String, dynamic> request) async {
    if (_closed) throw const GmUnavailable();
    final client = _client ??= HttpClient()
      ..connectionTimeout = const Duration(seconds: 5);
    return _send(client, request).timeout(
      const Duration(seconds: 12),
      onTimeout: () {
        client.close(force: true);
        if (identical(_client, client)) _client = null;
        throw const GmUnavailable();
      },
    );
  }

  Future<Map<String, dynamic>> _send(
    HttpClient client,
    Map<String, dynamic> request,
  ) async {
    final endpoint = settings.endpoint;
    final payload = utf8.encode(
      jsonEncode({
        ...request,
        if (endpoint.host == 'api.surplusintelligence.ai')
          'max_tokens': 1024
        else
          'max_completion_tokens': 1024,
      }),
    );
    final exchange = await client.postUrl(endpoint);
    exchange.followRedirects = false;
    exchange.headers.set(
      HttpHeaders.authorizationHeader,
      'Bearer ${settings.key}',
    );
    exchange.headers.contentType = ContentType.json;
    exchange.contentLength = payload.length;
    exchange.add(payload);
    final reply = await exchange.close();
    if (reply.statusCode != HttpStatus.ok) {
      // Throwing on the first body chunk cancels the response stream without
      // buffering a potentially huge upstream error body.
      await for (final _ in reply) {
        throw const GmUnavailable();
      }
      throw const GmUnavailable();
    }
    final body = <int>[];
    await for (final chunk in reply) {
      if (body.length + chunk.length > 32 * 1024) throw const GmUnavailable();
      body.addAll(chunk);
    }
    final decoded = jsonDecode(utf8.decode(body));
    if (decoded is! Map<String, dynamic>) throw const GmUnavailable();
    return decoded;
  }
}
