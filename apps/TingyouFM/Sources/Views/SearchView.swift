import SwiftUI

struct SearchView: View {
    let api: APIClient
    @Environment(LibraryStore.self) private var library
    @Environment(\.dynamicTypeSize) private var typeSize
    @State private var text = ""
    @State private var activeQuery: String?
    @State private var feed = CatalogFeed()
    @State private var clearsHistory = false

    private var keyword: String? { text.nilIfBlank }

    var body: some View {
        List {
            if let keyword {
                if activeQuery == keyword {
                    results(keyword)
                } else {
                    CatalogSkeleton()
                }
            } else if library.searches.isEmpty {
                ContentUnavailableView("搜索听书", systemImage: "magnifyingglass", description: Text("输入专辑、作者或播音名称。"))
                    .listRowSeparator(.hidden)
            } else {
                Section {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: typeSize.isAccessibilitySize ? 190 : 100), spacing: 8)], alignment: .leading, spacing: 8) {
                        ForEach(library.searches, id: \.self) { term in
                            Button {
                                text = term
                                submit(term)
                            } label: {
                                Text(term)
                                    .font(.subheadline.weight(.medium))
                                    .multilineTextAlignment(.center)
                                    .lineLimit(2)
                                    .frame(maxWidth: .infinity, minHeight: 44)
                                    .padding(.horizontal, 7)
                                    .background(ListeningStyle.elevated, in: .capsule)
                            }
                            .buttonStyle(.plain)
                        }
                    }
                    .padding(.vertical, 5)
                    .listRowSeparator(.hidden)
                } header: {
                    HStack {
                        Text("最近搜索").font(.headline).foregroundStyle(.primary)
                        Spacer()
                        Button("清空") { clearsHistory = true }
                            .font(.subheadline)
                            .frame(minWidth: 44, minHeight: 44)
                    }
                    .textCase(nil)
                }
            }
        }
        .listStyle(.plain)
        .navigationTitle("搜索")
        .searchable(text: $text, prompt: "专辑、作者或播音")
        .onSubmit(of: .search) {
            if let keyword { submit(keyword) }
        }
        .task(id: keyword) {
            feed.reset()
            activeQuery = nil
            guard let keyword else { return }
            do { try await Task.sleep(for: .milliseconds(350)) }
            catch { return }
            guard !Task.isCancelled, keyword == self.keyword, activeQuery != keyword else { return }
            activeQuery = keyword
            await feed.load(replacing: true, request: request(for: keyword))
        }
        .confirmationDialog("清空最近搜索？", isPresented: $clearsHistory, titleVisibility: .visible) {
            Button("清空", role: .destructive) { library.clearSearches() }
        }
    }

    @ViewBuilder
    private func results(_ term: String) -> some View {
        ForEach(feed.albums) { album in
            NavigationLink {
                AlbumDetailView(api: api, seed: album)
                    .onAppear { library.addSearch(term) }
            } label: {
                AlbumRow(album: album)
            }
        }
        if feed.albums.isEmpty {
            if let error = feed.error {
                RetryState(title: "搜索暂时不可用", symbol: "wifi.exclamationmark", message: error) {
                    Task { await feed.load(replacing: true, request: request(for: term)) }
                }
            } else if feed.page > 0 {
                RetryState(title: "没有找到结果", symbol: "magnifyingglass", message: "试试更短的专辑名、作者或播音名称。") {
                    Task { await feed.load(replacing: true, request: request(for: term)) }
                }
            } else {
                CatalogSkeleton()
            }
        }
        PageTail(feed: feed, request: request(for: term))
    }

    private func submit(_ term: String) {
        library.addSearch(term)
        // The query task owns debounce and cancellation for both typed and recent searches.
    }

    private func request(for term: String) -> (Int) async throws -> CatalogPage {
        { page in try await api.search(term, page: page) }
    }
}
