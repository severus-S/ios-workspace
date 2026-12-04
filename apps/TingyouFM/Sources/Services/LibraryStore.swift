import Foundation
import Observation

struct ListeningEntry: Codable, Identifiable, Sendable {
    let album: Album
    let lastChapterIdx: Int
    let lastPositionSec: Double
    let chapterTitle: String
    let duration: Double
    let updatedAt: Date
    var id: Int64 { album.id }
    var fraction: Double { duration > 0 ? min(1, lastPositionSec / duration) : 0 }
}

enum Preference {
    static let appearance = "appearance"
    static let defaultRate = "defaultRate"
    static let rewind = "rewindSeconds"
    static let forward = "forwardSeconds"
    static let descending = "chaptersDescending"
    static let lastAlbum = "lastAlbumId"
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
    }

    private var snapshot = Snapshot()
    private let file: URL?
    private var needsRecoveryCopy = false
    private var dirty = false
    private(set) var persistenceMessage: String?

    init() {
        file = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first?
            .appending(path: "library.json")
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
        UserDefaults.standard.set(String(album.id), forKey: Preference.lastAlbum)
        changed()
    }

    func deleteHistory(_ id: Int64) {
        snapshot.history.removeAll { $0.id == id }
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
