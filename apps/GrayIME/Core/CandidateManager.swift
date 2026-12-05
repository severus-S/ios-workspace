import Foundation

@MainActor
final class CandidateManager {
    private(set) var digits = ""
    private(set) var pinyin: [String] = []
    private(set) var chosenPinyin: String?
    private(set) var candidates: [Candidate] = []
    private(set) var version: UInt64 = 0
    private var originals: [Candidate] = []

    @discardableResult
    func update(_ digits: String, engine: InputEngine?, pinyin chosenPinyin: String? = nil) -> UInt64 {
        version &+= 1
        self.digits = digits
        self.chosenPinyin = chosenPinyin
        let result = engine?.lookup(digits, pinyin: chosenPinyin)
        pinyin = result?.pinyin ?? []
        originals = result?.candidates ?? []
        candidates = originals
        return version
    }

    func choose(_ text: String, version expectedVersion: UInt64) -> String? {
        guard version == expectedVersion, candidates.contains(where: { $0.text == text }) else { return nil }
        update("", engine: nil)
        return text
    }

    func request(configuration: RankingConfiguration, before: String, after: String) -> RankingRequest? {
        let prefix = Array(originals.prefix(configuration.candidateCount))
        guard prefix.count >= 2 else { return nil }
        var readings = Set<String>()
        let rankedPinyin = prefix.map(\.pinyin).filter { readings.insert($0).inserted }
        return RankingRequest(
            contextBefore: configuration.allowContext ? String(before.suffix(configuration.beforeLength)) : "",
            contextAfter: configuration.allowContext ? String(after.prefix(configuration.afterLength)) : "",
            keySequence: digits, pinyinCandidates: rankedPinyin, candidates: prefix.map(\.text)
        )
    }

    @discardableResult
    func apply(_ reordered: [String], from request: RankingRequest, version expected: UInt64) -> Bool {
        guard version == expected, digits == request.keySequence,
              originals.prefix(request.candidates.count).map(\.text) == request.candidates,
              reordered.count == request.candidates.count, Set(reordered) == Set(request.candidates),
              reordered != request.candidates else { return false }
        let byText = Dictionary(uniqueKeysWithValues: originals.prefix(reordered.count).map { ($0.text, $0) })
        candidates = reordered.compactMap { byText[$0] } + Array(originals.dropFirst(reordered.count))
        return true
    }

    func restoreLocal() {
        candidates = originals
    }
}
