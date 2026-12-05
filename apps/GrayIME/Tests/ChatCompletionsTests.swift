import Foundation
import XCTest
#if canImport(FoundationNetworking)
import FoundationNetworking
#endif
@testable import GrayIMECore

final class ChatCompletionsTests: XCTestCase {
    func testModelReceivesContextAndReturnsDifferentRanksForSameKey() async throws {
        let service = LLMService(protocolClasses: [StubModel.self])
        var config = RankingConfiguration()
        config.baseURL = "https://gray-model.example/v1"
        config.model = "test-model"
        let cases = [
            ("你好笨", "2", ["阿", "啊", "呵"], "啊"),
            ("你", "22", ["吧", "把", "巴", "爸"], "把"),
            ("走", "22", ["吧", "把", "巴", "爸"], "吧")
        ]
        for (before, digits, originals, best) in cases {
            let request = RankingRequest(contextBefore: before, contextAfter: "", keySequence: digits,
                                         pinyinCandidates: [digits == "2" ? "a" : "ba"], candidates: originals)
            let ranked = try await service.rank(request, configuration: config, key: "test-only")
            XCTAssertEqual(ranked.first, best)
            XCTAssertEqual(Set(ranked), Set(originals))
        }
    }

    func testMalformedAndInjectedResponsesAreRejectedAtTransportBoundary() async throws {
        let service = LLMService(protocolClasses: [StubModel.self])
        var config = RankingConfiguration()
        config.baseURL = "https://gray-model.example/v1"
        config.model = "test-model"
        for context in ["malformed", "injected"] {
            let request = RankingRequest(contextBefore: context, contextAfter: "", keySequence: "2",
                                         pinyinCandidates: ["a"], candidates: ["阿", "啊", "呵"])
            do {
                _ = try await service.rank(request, configuration: config, key: "test-only")
                XCTFail("Accepted an invalid model response")
            } catch let failure as LLMService.Failure {
                XCTAssertEqual(failure, .invalidResponse)
            }
        }
    }
}

private final class StubModel: URLProtocol, @unchecked Sendable {
    override class func canInit(with request: URLRequest) -> Bool { request.url?.host == "gray-model.example" }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }

    override func startLoading() {
        do {
            guard let url = request.url, url.path == "/v1/chat/completions", request.httpMethod == "POST",
                  request.value(forHTTPHeaderField: "Authorization") == "Bearer test-only",
                  let body = try bodyData(),
                  let outer = try JSONSerialization.jsonObject(with: body) as? [String: Any],
                  outer["model"] as? String == "test-model",
                  let messages = outer["messages"] as? [[String: String]],
                  messages.first?["role"] == "system", messages.last?["role"] == "user",
                  let content = messages.last?["content"] else { throw URLError(.badServerResponse) }
            let input = try JSONDecoder().decode(RankingRequest.self, from: Data(content.utf8))
            let best: String
            switch (input.contextBefore, input.keySequence) {
            case ("你好笨", "2"): best = "啊"
            case ("你", "22"): best = "把"
            case ("走", "22"): best = "吧"
            case ("injected", "2"): best = "额外词"
            case ("malformed", "2"): best = "阿"
            default: throw URLError(.badServerResponse)
            }
            let json = try JSONEncoder().encode(["ranked_candidates": [best] + input.candidates.filter { $0 != best }.prefix(input.candidates.count - 1)])
            let modelOutput = input.contextBefore == "malformed" ? "not JSON" : String(decoding: json, as: UTF8.self)
            let data = try JSONSerialization.data(withJSONObject: ["choices": [["message": ["content": modelOutput]]]])
            let response = try XCTUnwrap(HTTPURLResponse(url: url, statusCode: 200, httpVersion: "HTTP/1.1", headerFields: nil))
            client?.urlProtocol(self, didReceive: response, cacheStoragePolicy: .notAllowed)
            client?.urlProtocol(self, didLoad: data)
            client?.urlProtocolDidFinishLoading(self)
        } catch {
            client?.urlProtocol(self, didFailWithError: error)
        }
    }

    override func stopLoading() {}

    private func bodyData() throws -> Data? {
        if let bytes = request.httpBody { return bytes }
        guard let stream = request.httpBodyStream else { return nil }
        stream.open()
        defer { stream.close() }
        var data = Data()
        var buffer = [UInt8](repeating: 0, count: 4096)
        while true {
            let length = stream.read(&buffer, maxLength: 4096)
            if length < 0 { throw stream.streamError ?? URLError(.cannotDecodeRawData) }
            if length == 0 { return data }
            data.append(contentsOf: buffer.prefix(length))
        }
    }
}
