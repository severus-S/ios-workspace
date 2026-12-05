import Foundation

@MainActor
final class CandidateRanker {
    typealias Rank = @Sendable (RankingRequest, RankingConfiguration, String) async throws -> [String]
    private let rank: Rank
    private var task: Task<Void, Never>?
    private var generation: UInt64 = 0
    private let clock = ContinuousClock()
    private var lastStart: ContinuousClock.Instant?
    private var cache: [RankingRequest: [String]] = [:]
    private var cacheOrder: [RankingRequest] = []
    private var activeSettings: RankingConfiguration?

    init(rank: @escaping Rank = { try await LLMService().rank($0, configuration: $1, key: $2) }) {
        self.rank = rank
    }

    func cancel(clearCache: Bool = false) {
        generation &+= 1
        task?.cancel()
        task = nil
        if clearCache {
            cache.removeAll()
            cacheOrder.removeAll()
        }
    }

    func schedule(_ request: RankingRequest, settings: RankingConfiguration,
                  authorization: @escaping @MainActor () -> String?,
                  delivery: @escaping @MainActor ([String]) -> Void) {
        cancel(clearCache: activeSettings != settings)
        activeSettings = settings
        guard settings.canRank else { return }
        let version = generation
        task = Task { [weak self] in
            guard let self else { return }
            do {
                if let saved = cache[request], authorization() != nil {
                    delivery(saved)
                    return
                }
                let debounce = clock.now.advanced(by: .milliseconds(settings.debounceMilliseconds))
                let earliest = lastStart?.advanced(by: .milliseconds(settings.minimumIntervalMilliseconds)) ?? debounce
                try await clock.sleep(until: max(debounce, earliest))
                try Task.checkCancellation()
                guard version == generation, let key = authorization() else { return }
                lastStart = clock.now
                let result = try await rank(request, settings, key)
                try Task.checkCancellation()
                guard version == generation, authorization() == key else { return }
                remember(result, for: request)
                delivery(result)
            } catch {
                // Local candidates are already visible and remain valid.
            }
        }
    }

    private func remember(_ result: [String], for request: RankingRequest) {
        if cache[request] == nil {
            if cacheOrder.count == 32 { cache.removeValue(forKey: cacheOrder.removeFirst()) }
            cacheOrder.append(request)
        }
        cache[request] = result
    }
}
