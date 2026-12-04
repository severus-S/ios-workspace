import Foundation
import Observation

@MainActor
@Observable
final class LibrarySync {
    private enum SyncError: LocalizedError {
        case accessDenied, downloading, unsupportedVersion

        var errorDescription: String? {
            switch self {
            case .accessDenied: "无法访问所选文件夹。请在「文件」中重新选择 iCloud Drive 的同步文件夹。"
            case .downloading: "iCloud 正在下载资料库，将自动重试。"
            case .unsupportedVersion: "同步文件版本较新，请先更新当前设备上的播客。"
            }
        }
    }

    private static let bookmarkKey = "librarySyncFolderBookmark"
    private static let nameKey = "librarySyncFolderName"
    private let library: LibraryStore
    private var bookmark: Data?
    @ObservationIgnored private var worker: Task<Exchange, Error>?
    @ObservationIgnored private var revision = UUID()
    private(set) var folderName: String?
    private(set) var isSyncing = false
    private(set) var lastExchange: Date?
    private(set) var message: String?

    var isLinked: Bool { bookmark != nil }

    init(library: LibraryStore) {
        self.library = library
        bookmark = UserDefaults.standard.data(forKey: Self.bookmarkKey)
        folderName = UserDefaults.standard.string(forKey: Self.nameKey)
    }

    func link(_ folder: URL) async {
        guard folder.startAccessingSecurityScopedResource() else {
            message = SyncError.accessDenied.localizedDescription
            return
        }
        defer { folder.stopAccessingSecurityScopedResource() }
        do {
            let data = try folder.bookmarkData(options: .minimalBookmark, includingResourceValuesForKeys: nil, relativeTo: nil)
            unlink()
            bookmark = data
            folderName = folder.lastPathComponent
            UserDefaults.standard.set(data, forKey: Self.bookmarkKey)
            UserDefaults.standard.set(folderName, forKey: Self.nameKey)
            await syncNow()
        } catch {
            message = error.localizedDescription
        }
    }

    func unlink() {
        revision = UUID()
        worker?.cancel()
        worker = nil
        bookmark = nil
        folderName = nil
        lastExchange = nil
        message = nil
        isSyncing = false
        UserDefaults.standard.removeObject(forKey: Self.bookmarkKey)
        UserDefaults.standard.removeObject(forKey: Self.nameKey)
    }

    func iCloudAccountDidChange() {
        guard isLinked else { return }
        unlink()
        message = "iCloud 账户已更改，请重新选择同步文件夹。"
    }

    func syncNow() async {
        guard let bookmark, worker == nil else { return }
        let current = revision
        let local = library.cloudSnapshot()
        isSyncing = true
        message = nil
        let work = Task.detached(priority: .utility) { try Self.exchange(bookmark: bookmark, local: local) }
        worker = work
        defer {
            if revision == current {
                isSyncing = false
                worker = nil
            }
        }
        do {
            let result = try await work.value
            guard revision == current else { return }
            if let renewed = result.renewedBookmark {
                self.bookmark = renewed
                UserDefaults.standard.set(renewed, forKey: Self.bookmarkKey)
            }
            library.mergeCloudSnapshot(result.snapshot)
            lastExchange = .now
        } catch {
            if revision == current { message = error.localizedDescription }
        }
    }

    func refreshWhileActive() async {
        while !Task.isCancelled {
            await syncNow()
            do { try await Task.sleep(for: .seconds(25)) }
            catch { return }
        }
    }

    private struct Exchange: Sendable {
        let snapshot: LibraryCloudSnapshot
        let renewedBookmark: Data?
    }

    nonisolated private static func exchange(bookmark: Data, local: LibraryCloudSnapshot) throws -> Exchange {
        try Task.checkCancellation()
        var stale = false
        let folder = try URL(resolvingBookmarkData: bookmark, options: .withoutUI, relativeTo: nil, bookmarkDataIsStale: &stale)
        guard folder.startAccessingSecurityScopedResource() else { throw SyncError.accessDenied }
        defer { folder.stopAccessingSecurityScopedResource() }
        let renewed = stale ? try folder.bookmarkData(options: .minimalBookmark, includingResourceValuesForKeys: nil, relativeTo: nil) : nil
        let file = folder.appending(path: "TingyouFM-Library.json", directoryHint: .notDirectory)
        var coordinationError: NSError?
        var result: Result<LibraryCloudSnapshot, Error>?
        NSFileCoordinator().coordinate(writingItemAt: file, options: .forMerging, error: &coordinationError) { url in
            result = Result { try reconcile(file: url, local: local) }
        }
        if let coordinationError { throw coordinationError }
        guard let result else { throw SyncError.accessDenied }
        return try Exchange(snapshot: result.get(), renewedBookmark: renewed)
    }

    nonisolated private static func reconcile(file: URL, local: LibraryCloudSnapshot) throws -> LibraryCloudSnapshot {
        try Task.checkCancellation()
        let manager = FileManager.default
        let download = try? file.resourceValues(forKeys: [.ubiquitousItemDownloadingStatusKey]).ubiquitousItemDownloadingStatus
        if download == .notDownloaded {
            try manager.startDownloadingUbiquitousItem(at: file)
            throw SyncError.downloading
        }

        let remote: LibraryCloudSnapshot?
        do {
            remote = try decode(Data(contentsOf: file))
        } catch let error as NSError where error.domain == NSCocoaErrorDomain && error.code == NSFileReadNoSuchFileError {
            remote = nil
        }

        var merged = remote.map { local.merging($0) } ?? local
        let conflicts = NSFileVersion.unresolvedConflictVersionsOfItem(at: file) ?? []
        for conflict in conflicts {
            merged = try merged.merging(decode(Data(contentsOf: conflict.url)))
        }
        try Task.checkCancellation()
        if merged != remote || !conflicts.isEmpty {
            try JSONEncoder().encode(merged).write(to: file, options: .atomic)
        }
        for conflict in conflicts {
            conflict.isResolved = true
            try? conflict.remove()
        }
        return merged
    }

    nonisolated private static func decode(_ data: Data) throws -> LibraryCloudSnapshot {
        let snapshot = try JSONDecoder().decode(LibraryCloudSnapshot.self, from: data)
        guard snapshot.version == 1 else { throw SyncError.unsupportedVersion }
        return snapshot
    }
}
