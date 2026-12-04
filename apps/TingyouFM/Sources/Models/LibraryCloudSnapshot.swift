import Foundation

struct ListeningEntry: Codable, Equatable, Identifiable, Sendable {
    let album: Album
    let lastChapterIdx: Int
    let lastPositionSec: Double
    let chapterTitle: String
    let duration: Double
    let updatedAt: Date
    var id: Int64 { album.id }
    var fraction: Double { duration > 0 ? min(1, lastPositionSec / duration) : 0 }
}

struct LibraryCloudSnapshot: Codable, Equatable, Sendable {
    struct Change<Value: Codable & Equatable & Sendable>: Codable, Equatable, Sendable {
        let value: Value?
        let updatedAt: Date

        func merging(_ other: Self) -> Self {
            if updatedAt == other.updatedAt {
                return value == nil ? self : other
            }
            return updatedAt > other.updatedAt ? self : other
        }
    }

    var version = 1
    var favorites: [Int64: Change<Album>] = [:]
    var history: [Int64: Change<ListeningEntry>] = [:]

    func merging(_ other: Self) -> Self {
        Self(
            favorites: favorites.merging(other.favorites) { $0.merging($1) },
            history: history.merging(other.history) { $0.merging($1) }
        )
    }
}
