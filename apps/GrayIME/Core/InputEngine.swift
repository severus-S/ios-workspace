import Foundation

struct Candidate: Equatable, Sendable {
    let text: String
    let pinyin: String
    let weight: UInt32
    let exact: Bool
}

struct InputResult {
    let candidates: [Candidate]
    let pinyin: [String]
}

struct InputEngine {
    static let maxKeys = 18
    private let index: Data
    private let bucketCount: Int
    private let payloadStart: Int

    init(contentsOf url: URL) throws {
        let data = try Data(contentsOf: url, options: .alwaysMapped)
        guard data.count >= 12, data.prefix(8) == Data([71, 82, 65, 89, 84, 57, 1, 0]) else {
            throw CocoaError(.fileReadCorruptFile)
        }
        let count = data.withUnsafeBytes {
            Int(UInt32(littleEndian: $0.loadUnaligned(fromByteOffset: 8, as: UInt32.self)))
        }
        guard count > 0, count <= (data.count - 12) / 16 else { throw CocoaError(.fileReadCorruptFile) }
        index = data
        bucketCount = count
        payloadStart = 12 + count * 16
    }

    func lookup(_ digits: String, pinyin selected: String? = nil) -> InputResult {
        guard !digits.isEmpty, digits.utf8.count <= Self.maxKeys,
              digits.utf8.allSatisfy({ (50...57).contains($0) }),
              let key = UInt64(digits) else { return InputResult(candidates: [], pinyin: []) }
        let stored = entries(for: key)
        let composed = stored.contains(where: \.exact) ? nil : compose(Array(digits.utf8))
        let raw = composed.map { [$0] + stored } ?? stored
        var readings = Set<String>()
        var seen = Set<String>()
        let pinyin = raw.map(\.pinyin).filter { readings.insert($0).inserted }
        let candidates = raw.filter { (selected == nil || selected == $0.pinyin) && seen.insert($0.text).inserted }
        return InputResult(candidates: candidates, pinyin: pinyin)
    }

    private func entries(for key: UInt64) -> [Candidate] {
        let range: Range<Int>? = index.withUnsafeBytes { data in
            var lower = 0
            var upper = bucketCount
            while lower < upper {
                let middle = (lower + upper) / 2
                let offset = 12 + middle * 16
                let value = UInt64(littleEndian: data.loadUnaligned(fromByteOffset: offset, as: UInt64.self))
                if value < key {
                    lower = middle + 1
                } else if value > key {
                    upper = middle
                } else {
                    let start = payloadStart + Int(UInt32(littleEndian: data.loadUnaligned(fromByteOffset: offset + 8, as: UInt32.self)))
                    let length = Int(UInt32(littleEndian: data.loadUnaligned(fromByteOffset: offset + 12, as: UInt32.self)))
                    return start + length <= index.count ? start..<(start + length) : nil
                }
            }
            return nil
        }
        guard let range else { return [] }
        return String(decoding: index[range], as: UTF8.self).split(separator: "\n").compactMap { line in
            let columns = line.split(separator: "\t")
            guard columns.count == 4, let weight = UInt32(columns[2]) else { return nil }
            return Candidate(text: String(columns[0]), pinyin: String(columns[1]), weight: weight, exact: columns[3] == "1")
        }
    }

    private func compose(_ digits: [UInt8]) -> Candidate? {
        guard digits.count >= 4 else { return nil }
        struct Path {
            let candidate: Candidate
            let score: Double
        }
        var best = [Path?](repeating: nil, count: digits.count + 1)
        best[0] = Path(candidate: Candidate(text: "", pinyin: "", weight: 0, exact: true), score: 0)
        for start in digits.indices {
            guard let previous = best[start] else { continue }
            var key: UInt64 = 0
            for end in start..<digits.count {
                key = key * 10 + UInt64(digits[end] - 48)
                guard end - start >= 1, end - start < 12, !(start == 0 && end == digits.count - 1),
                      let next = entries(for: key).first, next.exact else { continue }
                let score = previous.score + log(Double(next.weight) + 1) - 19
                guard score > (best[end + 1]?.score ?? -.infinity) else { continue }
                let pinyin = [previous.candidate.pinyin, next.pinyin].filter { !$0.isEmpty }.joined(separator: " ")
                best[end + 1] = Path(candidate: Candidate(text: previous.candidate.text + next.text,
                    pinyin: pinyin, weight: min(previous.candidate.weight == 0 ? next.weight : previous.candidate.weight, next.weight),
                    exact: true), score: score)
            }
        }
        return best.last.flatMap { $0?.candidate }
    }
}
