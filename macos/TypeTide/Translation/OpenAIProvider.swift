//
//  OpenAIProvider.swift
//  TypeTide
//
//  OpenAI 兼容后端（chat/completions，SSE 流式）。
//  base URL 可指向官方或任意兼容端点。
//

import Foundation

struct OpenAIProvider: TranslationProvider {
    let id = "openai"
    let baseURL: String
    let apiKey: String
    let model: String

    init(baseURL: String = AppSettings.openAIBaseURL,
         apiKey: String = AppSettings.openAIKey,
         model: String = AppSettings.openAIModel) {
        self.baseURL = baseURL
        self.apiKey = apiKey
        self.model = model
    }

    func stream(_ request: TranslationRequest) -> AsyncThrowingStream<String, Error> {
        let baseURL = self.baseURL
        let apiKey = self.apiKey
        let model = self.model
        return AsyncThrowingStream { continuation in
            let task = Task {
                guard !apiKey.isEmpty else {
                    continuation.finish(throwing: TranslationError.notConfigured(L10n.backgroundText("Missing OpenAI API key", "尚未填写 OpenAI API 密钥")))
                    return
                }
                guard !baseURL.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
                    continuation.finish(throwing: TranslationError.notConfigured(L10n.backgroundText("Missing OpenAI-compatible base URL", "尚未填写 OpenAI 兼容服务的基础地址")))
                    return
                }
                guard let url = URL(string: baseURL.trimmingTrailingSlash + "/chat/completions") else {
                    continuation.finish(throwing: TranslationError.notConfigured(L10n.backgroundText("Invalid base URL", "基础地址无效")))
                    return
                }
                guard url.scheme?.lowercased() == "https" || isLoopback(url.host) else {
                    continuation.finish(throwing: TranslationError.notConfigured(
                        L10n.backgroundText("Refusing to send an API key over an insecure HTTP connection", "不能通过不安全的 HTTP 连接发送 API 密钥")))
                    return
                }

                var req = URLRequest(url: url)
                req.httpMethod = "POST"
                req.setValue("application/json", forHTTPHeaderField: "Content-Type")
                req.setValue("Bearer \(apiKey)", forHTTPHeaderField: "Authorization")

                let body: [String: Any] = [
                    "model": model,
                    "stream": true,
                    "temperature": 0.3,
                    "messages": [
                        ["role": "system", "content": TranslationPrompt.system(for: request)],
                        ["role": "user", "content": TranslationPrompt.user(for: request)]
                    ]
                ]
                req.httpBody = try? JSONSerialization.data(withJSONObject: body)

                do {
                    let (bytes, response) = try await URLSession.shared.bytes(for: req)
                    if let http = response as? HTTPURLResponse, !(200...299).contains(http.statusCode) {
                        var responseBody = ""
                        for try await line in bytes.lines {
                            responseBody += line
                            if responseBody.count >= 16_384 { break }
                        }
                        let detail = providerError(from: responseBody)
                        let message = detail.map { "HTTP \(http.statusCode): \($0)" } ?? "HTTP \(http.statusCode)"
                        continuation.finish(throwing: TranslationError.network(message))
                        return
                    }
                    for try await line in bytes.lines {
                        if Task.isCancelled { break }
                        if line.dropFirst(5).trimmingCharacters(in: .whitespaces) == "[DONE]" { break }
                        if let content = OpenAISSEDecoder.content(from: line) { continuation.yield(content) }
                    }
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: TranslationError.network(error.localizedDescription))
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }
}

extension OpenAIProvider {
    /// 按解析后的配置档构造
    init(profile: ModelProfile) {
        self.init(baseURL: profile.openAIBaseURL, apiKey: profile.openAIKey, model: profile.model)
    }
}

private func isLoopback(_ host: String?) -> Bool {
    guard let host = host?.lowercased() else { return false }
    return host == "localhost" || host == "127.0.0.1" || host == "::1" || host == "[::1]"
}

private func providerError(from body: String) -> String? {
    guard let data = body.data(using: .utf8),
          let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else {
        let trimmed = body.trimmingCharacters(in: .whitespacesAndNewlines)
        return trimmed.isEmpty ? nil : String(trimmed.prefix(500))
    }
    if let error = json["error"] as? [String: Any], let message = error["message"] as? String {
        return message
    }
    if let error = json["error"] as? String { return error }
    return json["message"] as? String
}

private extension String {
    var trimmingTrailingSlash: String {
        var s = self
        while s.hasSuffix("/") { s.removeLast() }
        return s
    }
}
