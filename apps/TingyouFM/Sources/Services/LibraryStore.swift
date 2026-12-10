import Foundation
import Observation

enum Preference {
    static let appearance = "appearance"
    static let defaultRate = "defaultRate"
    static let rewind = "rewindSeconds"
    static let forward = "forwardSeconds"
    static let descending = "chaptersDescending"
    static let lastAlbum = "ximalaya.lastAlbumId"
    static let bluetoothAutoplay = "bluetoothAutoplay"
    static let intro = "introSkipSeconds"
    static let outro = "outroSkipSeconds"
    static let segmentOptions = [0, 5, 10, 15, 20, 30, 45, 60, 90]
    static let rates: [Double] = [0.75, 1, 1.25, 1.5, 2, 2.5]
    static let skipOptions = [10, 15, 30, 45, 60]

    static func skipSeconds(_ key: String, fallback: Int) -> Int {
        let value = UserDefaults.standard.integer(forKey: key)
        return skipOptions.contains(value) ? value : fallback
    }
}

@MainActor
@Observable
final class LibraryStore {
    private struct Snapshot: Codable {
        var favorites: [Album] = []
        var history: [ListeningEntry] = []
        var searches: [String] = []
        var favoriteChanges: [Int64: Date]?
        var historyRemovals: [Int64: Date]?
    }

    private var snapshot = Snapshot()
    private let file: URL?
    private var needsRecoveryCopy = false
    private var dirty = false
    private(set) var persistenceMessage: String?

    init() {
        file = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first?
            .appending(path: "ximalaya-library.json")
        guard let file else { return }
        do {
            snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: file))
        } catch let error as NSError where error.domain == NSCocoaErrorDomain
            && error.code == NSFileReadNoSuchFileError {
            return
        } catch {
            needsRecoveryCopy = true
            persistenceMessage = "无法读取原有资料库。保存新记录前会先备份旧文件。"
        }
    }

    var favorites: [Album] { snapshot.favorites }
    var history: [ListeningEntry] { snapshot.history }
    var searches: [String] { snapshot.searches }
    var latest: ListeningEntry? { history.first }

    func entry(for id: Int64) -> ListeningEntry? { history.first { $0.id == id } }
    func isFavorite(_ album: Album) -> Bool { favorites.contains { $0.id == album.id } }

    func toggleFavorite(_ album: Album) {
        if snapshot.favoriteChanges == nil {
            snapshot.favoriteChanges = Dictionary(snapshot.favorites.enumerated().map {
                ($0.element.id, Date(timeIntervalSince1970: Double(snapshot.favorites.count - $0.offset)))
            }, uniquingKeysWith: max)
        }
        snapshot.favoriteChanges?[album.id] = .now
        if isFavorite(album) {
            snapshot.favorites.removeAll { $0.id == album.id }
        } else {
            snapshot.favorites.insert(album, at: 0)
        }
        changed()
    }

    func record(album: Album, chapter: Chapter, position: Double, duration: Double) {
        let entry = ListeningEntry(
            album: album, lastChapterIdx: chapter.index, lastPositionSec: position,
            chapterTitle: chapter.title, duration: duration, updatedAt: .now
        )
        snapshot.history.removeAll { $0.id == album.id }
        snapshot.history.insert(entry, at: 0)
        snapshot.historyRemovals?.removeValue(forKey: album.id)
        UserDefaults.standard.set(String(album.id), forKey: Preference.lastAlbum)
        changed()
    }

    func deleteHistory(_ id: Int64) {
        snapshot.history.removeAll { $0.id == id }
        if snapshot.historyRemovals == nil { snapshot.historyRemovals = [:] }
        snapshot.historyRemovals?[id] = .now
        if UserDefaults.standard.string(forKey: Preference.lastAlbum) == String(id) {
            UserDefaults.standard.set(latest.map { String($0.id) }, forKey: Preference.lastAlbum)
        }
        changed()
    }

    func addSearch(_ keyword: String) {
        guard let keyword = keyword.nilIfBlank else { return }
        snapshot.searches.removeAll { $0.compare(keyword, options: [.caseInsensitive, .widthInsensitive]) == .orderedSame }
        snapshot.searches.insert(keyword, at: 0)
        snapshot.searches = Array(snapshot.searches.prefix(20))
        changed()
    }

    func clearSearches() {
        snapshot.searches = []
        changed()
    }

    func cloudSnapshot() -> LibraryCloudSnapshot {
        var cloud = LibraryCloudSnapshot()
        for (id, date) in snapshot.favoriteChanges ?? [:] {
            cloud.favorites[id] = .init(value: nil, updatedAt: date)
        }
        for (offset, album) in favorites.enumerated() {
            let date = snapshot.favoriteChanges?[album.id] ?? Date(timeIntervalSince1970: Double(favorites.count - offset))
            cloud.favorites[album.id] = .init(value: album, updatedAt: date)
        }
        for (id, date) in snapshot.historyRemovals ?? [:] {
            cloud.history[id] = .init(value: nil, updatedAt: date)
        }
        for entry in history {
            cloud.history[entry.id] = .init(value: entry, updatedAt: entry.updatedAt)
        }
        return cloud
    }

    func mergeCloudSnapshot(_ remote: LibraryCloudSnapshot) {
        let local = cloudSnapshot()
        let merged = local.merging(remote)
        guard merged != local else { return }
        var activeFavorites: [(album: Album, date: Date)] = []
        for change in merged.favorites.values {
            if let album = change.value { activeFavorites.append((album, change.updatedAt)) }
        }
        activeFavorites.sort { lhs, rhs in
            if lhs.date == rhs.date { return lhs.album.id < rhs.album.id }
            return lhs.date > rhs.date
        }
        snapshot.favorites = activeFavorites.map { $0.album }
        snapshot.favoriteChanges = merged.favorites.mapValues { $0.updatedAt }

        var activeHistory: [ListeningEntry] = []
        var removedHistory: [Int64: Date] = [:]
        for (id, change) in merged.history {
            if let entry = change.value {
                activeHistory.append(entry)
            } else {
                removedHistory[id] = change.updatedAt
            }
        }
        activeHistory.sort { lhs, rhs in
            if lhs.updatedAt == rhs.updatedAt { return lhs.id < rhs.id }
            return lhs.updatedAt > rhs.updatedAt
        }
        snapshot.history = activeHistory
        snapshot.historyRemovals = removedHistory
        UserDefaults.standard.set(latest.map { String($0.id) }, forKey: Preference.lastAlbum)
        changed()
    }

    func save() {
        guard dirty else { return }
        guard let file else {
            persistenceMessage = "暂时无法访问本机资料库。"
            return
        }
        do {
            let directory = file.deletingLastPathComponent()
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            if needsRecoveryCopy {
                let copy = directory.appending(path: "library-recovery-\(UUID().uuidString).json")
                try FileManager.default.copyItem(at: file, to: copy)
                needsRecoveryCopy = false
            }
            try JSONEncoder().encode(snapshot).write(to: file, options: .atomic)
            dirty = false
            persistenceMessage = nil
        } catch {
            persistenceMessage = "暂时无法保存收听记录，请重试。"
        }
    }

    private func changed() {
        dirty = true
        save()
    }
}
