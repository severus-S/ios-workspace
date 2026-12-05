import Foundation
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif

struct LLMService: Sendable {
    private let protocolClasses: [AnyClass]

    init(protocolClasses: [AnyClass] = []) {
        self.protocolClasses = protocolClasses
    }

    enum Failure: LocalizedError, Equatable {
        case configuration
        case status(Int)
        case invalidResponse

        var errorDescription: String? {
            switch self {
            case .configuration: return "请检查服务地址与模型名称。"
            case .status(let code): return "服务返回 HTTP \(code)。请核对地址、模型和密钥。"
            case .invalidResponse: return "模型未返回完整、有效的候选排序 JSON。"
            }
        }
    }

    private struct Body: Encodable {
        struct Message: Encodable {
            let role: String
            let content: String
        }
        let model: String
        let temperature: Double
        let max_tokens: Int
        let messages: [Message]
    }

    private struct Envelope: Decodable {
        struct Choice: Decodable {
            struct Message: Decodable { let content: String }
            let message: Message
        }
        let choices: [Choice]
    }

    private struct Ranking: Decodable {
        let ranked_candidates: [String]
    }

    private final class NoRedirects: NSObject, URLSessionTaskDelegate, @unchecked Sendable {
        func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                        newRequest request: URLRequest, completionHandler: @escaping @Sendable (URLRequest?) -> Void) {
            completionHandler(nil)
        }
    }

    static func validate(_ content: String, for originals: [String]) throws -> [String] {
        guard content.utf8.count <= 32_768,
              let ranked = try? JSONDecoder().decode(Ranking.self, from: Data(content.utf8)).ranked_candidates,
              ranked.count == originals.count, Set(ranked).count == ranked.count,
              Set(ranked.map { Data($0.utf8) }) == Set(originals.map { Data($0.utf8) }) else {
            throw Failure.invalidResponse
        }
        return ranked
    }

    func rank(_ input: RankingRequest, configuration raw: RankingConfiguration, key: String) async throws -> [String] {
        let configuration = raw.validated
        let model = configuration.model.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let endpoint = configuration.endpoint, !model.isEmpty else { throw Failure.configuration }
        let serialized = try JSONEncoder().encode(input)
        let body = Body(model: model, temperature: configuration.temperature, max_tokens: configuration.maxTokens,
                        messages: [
                            .init(role: "system", content: configuration.systemPrompt),
                            .init(role: "user", content: String(decoding: serialized, as: UTF8.self))
                        ])
        var request = URLRequest(url: endpoint, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: configuration.timeout)
        request.httpMethod = "POST"
        request.httpBody = try JSONEncoder().encode(body)
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        if !key.isEmpty { request.setValue("Bearer " + key, forHTTPHeaderField: "Authorization") }

        let sessionConfig = URLSessionConfiguration.ephemeral
        if !protocolClasses.isEmpty {
            sessionConfig.protocolClasses = protocolClasses
        }
        sessionConfig.urlCache = nil
        sessionConfig.httpCookieStorage = nil
        sessionConfig.urlCredentialStorage = nil
        sessionConfig.timeoutIntervalForResource = configuration.timeout
        sessionConfig.timeoutIntervalForRequest = configuration.timeout
        let session = URLSession(configuration: sessionConfig, delegate: NoRedirects(), delegateQueue: nil)
        defer { session.invalidateAndCancel() }
        try Task.checkCancellation()

        #if canImport(FoundationNetworking)
        let (bodyData, response) = try await session.data(for: request)
        try Self.checkHTTP(response)
        guard bodyData.count <= 128 * 1024 else { throw Failure.invalidResponse }
        #else
        let (bytes, response) = try await session.bytes(for: request)
        try Self.checkHTTP(response)
        var bodyData = Data()
        for try await byte in bytes {
            guard bodyData.count < 128 * 1024 else { throw Failure.invalidResponse }
            bodyData.append(byte)
        }
        #endif
        guard let content = try? JSONDecoder().decode(Envelope.self, from: bodyData).choices.first?.message.content else {
            throw Failure.invalidResponse
        }
        return try Self.validate(content, for: input.candidates)
    }

    private static func checkHTTP(_ response: URLResponse) throws {
        guard let http = response as? HTTPURLResponse else { throw Failure.invalidResponse }
        guard (200..<300).contains(http.statusCode) else { throw Failure.status(http.statusCode) }
    }
}
