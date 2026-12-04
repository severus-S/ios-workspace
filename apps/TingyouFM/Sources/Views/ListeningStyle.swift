import Observation
import SwiftUI
import UIKit

enum ListeningStyle {
    static let tint = Color(uiColor: UIColor { traits in
        switch (traits.userInterfaceStyle, traits.accessibilityContrast) {
        case (.dark, .high): UIColor(red: 0.85, green: 0.73, blue: 1, alpha: 1)
        case (.dark, _): UIColor(red: 0.75, green: 0.61, blue: 0.99, alpha: 1)
        case (_, .high): UIColor(red: 0.31, green: 0.15, blue: 0.55, alpha: 1)
        default: UIColor(red: 0.39, green: 0.19, blue: 0.67, alpha: 1)
        }
    })

    static let surface = Color(uiColor: .systemBackground)
    static let elevated = Color(uiColor: .secondarySystemBackground)
}

struct ArtworkView: View {
    let url: URL?
    var radius: CGFloat = 10

    var body: some View {
        Color.clear
            .aspectRatio(1, contentMode: .fit)
            .overlay {
                if let url {
                    AsyncImage(url: url) { phase in
                        if let image = phase.image {
                            image.resizable().scaledToFill()
                        } else {
                            fallback
                        }
                    }
                } else {
                    fallback
                }
            }
            .clipShape(.rect(cornerRadius: radius))
            .overlay {
                RoundedRectangle(cornerRadius: radius)
                    .strokeBorder(.primary.opacity(0.17), lineWidth: 0.5)
                    .allowsHitTesting(false)
            }
            .accessibilityHidden(true)
    }

    private var fallback: some View {
        ListeningStyle.elevated.overlay {
            Image(systemName: "book.closed")
                .font(.title3.weight(.medium))
                .foregroundStyle(ListeningStyle.tint)
        }
    }
}

struct AlbumRow: View {
    let album: Album

    var body: some View {
        HStack(spacing: 13) {
            ArtworkView(url: album.artwork)
                .frame(width: 54)
            VStack(alignment: .leading, spacing: 5) {
                Text(album.title)
                    .font(.headline)
                    .lineLimit(2)
                if !album.credits.isEmpty {
                    Text(album.credits).font(.subheadline).foregroundStyle(.secondary).lineLimit(1)
                }
                let meta = [album.type?.nilIfBlank, album.count.map { "\($0) 集" }, album.statusLabel]
                    .compactMap { $0 }.joined(separator: " · ")
                if !meta.isEmpty {
                    Text(meta).font(.caption).foregroundStyle(.secondary).lineLimit(2)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .padding(.vertical, 4)
        .accessibilityElement(children: .combine)
    }
}

struct CatalogSkeleton: View {
    var body: some View {
        ForEach(0..<6) { index in
            HStack(spacing: 13) {
                RoundedRectangle(cornerRadius: 10).fill(.tertiary).frame(width: 54, height: 54)
                VStack(alignment: .leading, spacing: 7) {
                    Text("专辑名称与标题").font(.headline)
                    Text("作者 · 播音").font(.subheadline)
                    Text("00 集").font(.caption)
                }
            }
            .redacted(reason: .placeholder)
            .accessibilityElement(children: .ignore)
            .accessibilityLabel("正在加载")
            .accessibilityHidden(index != 0)
        }
    }
}

struct RetryState: View {
    let title: String
    let symbol: String
    let message: String
    let retry: () -> Void

    var body: some View {
        ContentUnavailableView {
            Label(title, systemImage: symbol)
        } description: {
            Text(message)
        } actions: {
            Button("重试", action: retry).buttonStyle(.bordered)
        }
    }
}

struct CatalogRows: View {
    let api: APIClient
    let albums: [Album]

    var body: some View {
        ForEach(albums) { album in
            NavigationLink {
                AlbumDetailView(api: api, seed: album)
            } label: {
                AlbumRow(album: album)
            }
        }
    }
}

func clockText(_ seconds: Double) -> String {
    guard seconds.isFinite, seconds >= 0, seconds < Double(Int.max) else { return "0:00" }
    let time = Int(seconds)
    if time >= 3600 { return String(format: "%d:%02d:%02d", time / 3600, time / 60 % 60, time % 60) }
    return String(format: "%d:%02d", time / 60, time % 60)
}

func rateText(_ value: Double) -> String {
    "\(value.formatted(.number.precision(.fractionLength(0...2))))×"
}

@MainActor
@Observable
final class CatalogFeed {
    private(set) var albums: [Album] = []
    private(set) var page = 0
    private(set) var hasMore = false
    private(set) var isLoading = false
    private(set) var error: String?
    private var revision = UUID()
    private var failedReplacing = false

    func reset() {
        revision = UUID()
        failedReplacing = false
        albums = []
        page = 0
        hasMore = false
        error = nil
        isLoading = false
    }

    func load(
        replacing: Bool = false,
        request: (Int) async throws -> CatalogPage
    ) async {
        if replacing { revision = UUID() }
        else if isLoading || (page > 0 && !hasMore) { return }
        let current = revision
        isLoading = true
        error = nil
        defer { if revision == current { isLoading = false } }
        do {
            let next = replacing ? 1 : page + 1
            let result = try await request(next)
            guard current == revision, !Task.isCancelled else { return }
            if replacing { albums = [] }
            var seen = Set(albums.map(\.id))
            albums += result.albums.filter { seen.insert($0.id).inserted }
            page = next
            hasMore = result.hasMore && !result.albums.isEmpty
        } catch {
            guard current == revision, !Task.isCancelled else { return }
            failedReplacing = replacing
            self.error = error.localizedDescription
        }
    }

    func retry(request: (Int) async throws -> CatalogPage) async {
        await load(replacing: failedReplacing, request: request)
    }
}

struct PageTail: View {
    let feed: CatalogFeed
    let request: (Int) async throws -> CatalogPage

    var body: some View {
        if !feed.albums.isEmpty && (feed.hasMore || feed.error != nil) {
            VStack(alignment: .center, spacing: 6) {
                if let error = feed.error {
                    Text(error).font(.footnote).foregroundStyle(.secondary)
                    Button("重试") { Task { await feed.retry(request: request) } }
                } else {
                    Text("正在加载更多")
                        .font(.footnote)
                        .redacted(reason: .placeholder)
                        .task(id: feed.page) { await feed.load(request: request) }
                }
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 6)
            .listRowSeparator(.hidden)
        }
    }
}
