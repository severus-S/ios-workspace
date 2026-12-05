import Foundation
import XCTest
@testable import GrayIMECore

final class GrayIMECoreTests: XCTestCase {
    private func engine() throws -> InputEngine {
        let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
        return try InputEngine(contentsOf: root.appendingPathComponent("Keyboard/Resources/T9.graylex"))
    }

    private func settings() -> RankingConfiguration {
        var config = RankingConfiguration()
        config.aiEnabled = true
        config.allowContext = true
        config.baseURL = "https://example.test/v1"
        config.model = "test-model"
        config.debounceMilliseconds = 50
        config.minimumIntervalMilliseconds = 150
        return config
    }

    func testExactCandidatesAndOfflinePhrases() throws {
        let engine = try engine()
        let one = engine.lookup("2")
        XCTAssertTrue(one.candidates.contains(where: { $0.text == "啊" && $0.pinyin == "a" && $0.exact }))
        let two = engine.lookup("22")
        XCTAssertTrue(Set(["吧", "把", "巴", "爸"]).isSubset(of: Set(two.candidates.prefix(40).map(\.text))))
        XCTAssertTrue(two.pinyin.contains("ba"))
        XCTAssertEqual(Set(engine.lookup("22", pinyin: "ba").candidates.map(\.pinyin)), ["ba"])
        XCTAssertTrue(engine.lookup("64426").candidates.contains(where: { $0.text == "你好" && $0.exact }))
        XCTAssertTrue(engine.lookup("94664486").candidates.contains(where: { $0.text == "中国" && $0.exact }))
        XCTAssertFalse(engine.lookup("222").candidates.isEmpty)
        XCTAssertTrue(engine.lookup("102").candidates.isEmpty)
    }

    func testAPIFormatAndStrictPermutation() throws {
        let input = RankingRequest.test
        let body = try XCTUnwrap(JSONSerialization.jsonObject(with: JSONEncoder().encode(input)) as? [String: Any])
        XCTAssertEqual(body["context_before"] as? String, "你好笨")
        XCTAssertEqual(body["key_sequence"] as? String, "2")
        XCTAssertEqual(body["pinyin_candidates"] as? [String], ["a"])
        XCTAssertEqual(try LLMService.validate(#"{"ranked_candidates":["啊","阿","呵"]}"#, for: input.candidates), ["啊", "阿", "呵"])
        for invalid in [
            "not-json", #"{"ranked_candidates":["啊","阿","骗"]}"#,
            #"{"ranked_candidates":["啊","阿","阿"]}"#, #"{"ranked_candidates":["阿","呵"]}"#,
            #"{"ranked_candidates":["啊","阿","呵","吧"]}"#
        ] {
            XCTAssertThrowsError(try LLMService.validate(invalid, for: input.candidates))
        }
        XCTAssertThrowsError(try LLMService.validate(#"{"ranked_candidates":["\u0065\u0301"]}"#, for: ["é"]))
    }

    @MainActor
    func testContextualResultsAndExplicitSelection() async throws {
        let engine = try engine()
        let config = settings()
        let manager = CandidateManager()
        let ranker = CandidateRanker { request, _, _ in
            let first: String
            switch request.contextBefore {
            case "你好笨": first = "啊"
            case "你": first = "把"
            default: first = "吧"
            }
            return [first] + request.candidates.filter { $0 != first }
        }
        for (before, digits, expected) in [("你好笨", "2", "啊"), ("你", "22", "把"), ("走", "22", "吧")] {
            let version = manager.update(digits, engine: engine)
            let request = try XCTUnwrap(manager.request(configuration: config, before: before, after: ""))
            XCTAssertEqual(request.candidates.count, 40)
            let completion = expectation(description: before)
            ranker.schedule(request, settings: config, authorization: { "mock" }) { result in
                _ = manager.apply(result, from: request, version: version)
                completion.fulfill()
            }
            await fulfillment(of: [completion], timeout: 2)
            XCTAssertEqual(manager.candidates.first?.text, expected)
            XCTAssertEqual(manager.digits, digits)
            XCTAssertNil(manager.choose(expected, version: version &+ 1))
            XCTAssertEqual(manager.choose(expected, version: version), expected)
            XCTAssertTrue(manager.digits.isEmpty)
            XCTAssertNil(manager.choose(expected, version: version))
        }
    }

    @MainActor
    func testContextLimitAndConsent() throws {
        let manager = CandidateManager()
        manager.update("22", engine: try engine())
        var config = settings()
        let before = "开头" + String(repeating: "👨‍👩‍👧‍👦", count: 80)
        let after = String(repeating: "文", count: 20) + "更多"
        let input = try XCTUnwrap(manager.request(configuration: config, before: before, after: after))
        XCTAssertEqual(input.contextBefore.count, 80)
        XCTAssertEqual(input.contextBefore.first, "👨‍👩‍👧‍👦")
        XCTAssertEqual(input.contextAfter.count, 20)
        config.allowContext = false
        let blocked = try XCTUnwrap(manager.request(configuration: config, before: before, after: after))
        XCTAssertEqual(blocked.contextBefore, "")
        XCTAssertEqual(blocked.contextAfter, "")
    }

    @MainActor
    func testNewestVersionWinsEvenAfterCancellationIgnoredByTransport() async throws {
        let engine = try engine()
        let manager = CandidateManager()
        let config = settings()
        let started = expectation(description: "request 2 started")
        let obsolete = expectation(description: "obsolete delivery")
        obsolete.isInverted = true
        let current = expectation(description: "current delivery")
        let ranker = CandidateRanker { request, _, _ in
            if request.keySequence == "2" {
                started.fulfill()
                await withCheckedContinuation { (resume: CheckedContinuation<Void, Never>) in
                    DispatchQueue.global().asyncAfter(deadline: .now() + 0.32) { resume.resume() }
                }
            }
            return Array(request.candidates.reversed())
        }

        let oldVersion = manager.update("2", engine: engine)
        let old = try XCTUnwrap(manager.request(configuration: config, before: "", after: ""))
        ranker.schedule(old, settings: config, authorization: { "" }) { _ in obsolete.fulfill() }
        await fulfillment(of: [started], timeout: 2)
        for digits in ["22", "222"] {
            let version = manager.update(digits, engine: engine)
            let request = try XCTUnwrap(manager.request(configuration: config, before: "", after: ""))
            ranker.schedule(request, settings: config, authorization: { "" }) { results in
                if digits == "222", manager.apply(results, from: request, version: version) {
                    current.fulfill()
                } else {
                    obsolete.fulfill()
                }
            }
        }
        await fulfillment(of: [current, obsolete], timeout: 1)
        XCTAssertEqual(manager.digits, "222")
        XCTAssertFalse(manager.apply(Array(old.candidates.reversed()), from: old, version: oldVersion))
    }

    @MainActor
    func testNetworkFailureAndDisabledGatePreserveLocalOrder() async throws {
        let engine = try engine()
        let manager = CandidateManager()
        let config = settings()
        let failed = expectation(description: "transport attempted")
        let delivered = expectation(description: "failure delivered")
        delivered.isInverted = true
        let ranker = CandidateRanker { _, _, _ in
            failed.fulfill()
            throw URLError(.notConnectedToInternet)
        }
        manager.update("22", engine: engine)
        let originals = manager.candidates
        let request = try XCTUnwrap(manager.request(configuration: config, before: "", after: ""))
        ranker.schedule(request, settings: config, authorization: { "" }) { _ in delivered.fulfill() }
        await fulfillment(of: [failed, delivered], timeout: 0.4)
        XCTAssertEqual(manager.candidates, originals)

        var off = config
        off.aiEnabled = false
        ranker.schedule(request, settings: off, authorization: {
            XCTFail("Disabled profiles must not reach authorization")
            return ""
        }, delivery: { _ in XCTFail("Disabled profiles must not deliver") })
        try await Task.sleep(nanoseconds: 100_000_000)
        XCTAssertEqual(manager.candidates, originals)
    }

    func testEndpoint() {
        var config = settings()
        XCTAssertEqual(config.endpoint?.absoluteString, "https://example.test/v1/chat/completions")
        config.baseURL = "https://example.test"
        XCTAssertEqual(config.endpoint?.absoluteString, "https://example.test/v1/chat/completions")
        config.baseURL = "https://example.test/v1/chat/completions/"
        XCTAssertEqual(config.endpoint?.absoluteString, "https://example.test/v1/chat/completions")
        config.baseURL = "http://example.test/v1"
        XCTAssertNil(config.endpoint)
        config.baseURL = "http://127.0.0.1:1234/v1"
        XCTAssertNotNil(config.endpoint)
        config.baseURL = "https://key@example.test/v1"
        XCTAssertNil(config.endpoint)
    }
}
