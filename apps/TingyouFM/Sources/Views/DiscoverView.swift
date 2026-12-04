import SwiftUI

struct DiscoverView: View {
    let api: APIClient
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var section = RankSection.recommend
    @State private var feed = CatalogFeed()

    var body: some View {
        List {
            ScrollView(.horizontal) {
                GlassEffectContainer(spacing: 7) {
                    HStack(spacing: 7) {
                        ForEach(RankSection.allCases) { option in
                            rankButton(option)
                        }
                    }
                    .padding(.horizontal, 2)
                    .padding(.vertical, 5)
                }
            }
            .scrollIndicators(.hidden)
            .listRowSeparator(.hidden)
            if let first = featured {
                NavigationLink {
                    AlbumDetailView(api: api, seed: first)
                } label: {
                    featuredAlbum(first)
                }
                .listRowSeparator(.hidden)
                Section("推荐榜单") {
                    CatalogRows(api: api, albums: Array(feed.albums.dropFirst()))
                }
            } else {
                CatalogRows(api: api, albums: feed.albums)
            }
            if feed.albums.isEmpty {
                if let error = feed.error {
                    RetryState(title: "暂时无法打开榜单", symbol: "wifi.exclamationmark", message: error) {
                        let selected = section
                        Task { await reload(selected) }
                    }
                } else if feed.page > 0 {
                    RetryState(title: "榜单暂时为空", symbol: "books.vertical", message: "可以切换榜单，或稍后再试。") {
                        let selected = section
                        Task { await reload(selected) }
                    }
                } else {
                    CatalogSkeleton()
                }
            }
            PageTail(feed: feed, request: request(for: section))
        }
        .listStyle(.plain)
        .navigationTitle("发现")
        .navigationBarTitleDisplayMode(.large)
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                NavigationLink {
                    CategoryView(api: api)
                } label: {
                    Label("分类筛选", systemImage: "line.3.horizontal.decrease")
                }
            }
        }
        .task(id: section) {
            guard feed.page == 0, feed.error == nil else { return }
            let selected = section
            await reload(selected)
        }
        .refreshable { await reload(section) }
    }

    private var featured: Album? { section == .recommend ? feed.albums.first : nil }

    private func rankButton(_ option: RankSection) -> some View {
        let selected = section == option
        return Button {
            guard !selected else { return }
            feed.reset()
            withAnimation(reduceMotion ? nil : .spring(response: 0.3, dampingFraction: 0.84)) {
                section = option
            }
        } label: {
            let label = Text(option.title)
                .font(.subheadline.weight(selected ? .semibold : .medium))
                .foregroundStyle(selected ? ListeningStyle.tint : Color.primary)
                .padding(.horizontal, 13)
                .frame(minHeight: 44)
            if selected && !reduceTransparency {
                label.glassEffect(.regular.interactive(), in: .capsule)
            } else if selected {
                label.background(ListeningStyle.elevated, in: .capsule)
            } else {
                label
            }
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(selected ? .isSelected : [])
    }

    private func featuredAlbum(_ album: Album) -> some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 16) {
                ArtworkView(url: album.artwork, radius: 14).frame(width: 110)
                featureText(album)
            }
            VStack(alignment: .leading, spacing: 13) {
                ArtworkView(url: album.artwork, radius: 14).frame(maxWidth: 140)
                featureText(album)
            }
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(ListeningStyle.elevated, in: .rect(cornerRadius: 19))
        .padding(.vertical, 6)
    }

    private func featureText(_ album: Album) -> some View {
        VStack(alignment: .leading, spacing: 7) {
            Text(album.title).font(.title3.bold()).lineLimit(3)
            if !album.credits.isEmpty {
                Text(album.credits).font(.subheadline).foregroundStyle(.secondary).lineLimit(2)
            }
            if let summary = album.summary {
                Text(summary).font(.footnote).foregroundStyle(.secondary).lineLimit(2)
            }
        }
    }

    private func request(for section: RankSection) -> (Int) async throws -> CatalogPage {
        { page in try await api.rank(section, page: page) }
    }

    private func reload(_ selected: RankSection) async {
        await feed.load(replacing: true, request: request(for: selected))
    }
}

struct CategoryView: View {
    let api: APIClient
    @State private var filters: Filters?
    @State private var filterError: String?
    @State private var query = CategoryQuery()
    @State private var feed = CatalogFeed()

    var body: some View {
        List {
            if let filters {
                Section("筛选条件") { controls(filters) }
                Section("专辑") {
                    CatalogRows(api: api, albums: feed.albums)
                    if feed.albums.isEmpty {
                        if let error = feed.error {
                            RetryState(title: "暂时无法加载分类", symbol: "wifi.exclamationmark", message: error) {
                                let selected = query
                                Task { await reload(selected) }
                            }
                        } else if feed.page > 0 {
                            RetryState(title: "没有匹配的专辑", symbol: "line.3.horizontal.decrease", message: "可调整分类、排序或连载状态。") {
                                let selected = query
                                Task { await reload(selected) }
                            }
                        } else {
                            CatalogSkeleton()
                        }
                    }
                    PageTail(feed: feed, request: request(for: query))
                }
            } else if let filterError {
                RetryState(title: "暂时无法读取筛选条件", symbol: "wifi.exclamationmark", message: filterError) {
                    Task { await loadFilters() }
                }
            } else {
                CatalogSkeleton()
            }
        }
        .navigationTitle("分类")
        .navigationBarTitleDisplayMode(.inline)
        .task {
            if filters == nil { await loadFilters() }
        }
        .task(id: filters == nil ? nil : query) {
            if filters != nil {
                let selected = query
                await reload(selected)
            }
        }
        .refreshable {
            if filters == nil { await loadFilters() }
            else { await reload(query) }
        }
    }

    private func controls(_ filters: Filters) -> some View {
        Group {
            Menu {
                ForEach(filters.categories) { category in
                    Section(category.name) {
                        Button {
                            update { $0.category = category.id; $0.type = nil }
                        } label: {
                            choice("全部\(category.name)", selected: query.category == category.id && query.type == nil)
                        }
                        ForEach(category.types ?? []) { type in
                            Button {
                                update { $0.category = category.id; $0.type = type.id }
                            } label: {
                                choice(type.name, selected: query.type == type.id)
                            }
                        }
                    }
                }
            } label: {
                LabeledContent("分类", value: selectedCategory(filters))
            }
            Picker("排序", selection: Binding(get: { query.sort }, set: { newValue in update { $0.sort = newValue } })) {
                ForEach(filters.sorts) { option in Text(option.name).tag(option.key) }
            }
            Picker("状态", selection: Binding(get: { query.status }, set: { newValue in update { $0.status = newValue } })) {
                Text("全部状态").tag(nil as Int?)
                ForEach(filters.statuses) { option in Text(option.name).tag(Optional(option.key)) }
            }
        }
    }

    private func choice(_ title: String, selected: Bool) -> some View {
        if selected { return Label(title, systemImage: "checkmark") }
        return Label(title, systemImage: "book.closed")
    }

    private func selectedCategory(_ filters: Filters) -> String {
        let category = filters.categories.first { $0.id == query.category }
        let type = category?.types?.first { $0.id == query.type }
        return type?.name ?? category?.name ?? "全部分类"
    }

    private func update(_ change: (inout CategoryQuery) -> Void) {
        var next = query
        change(&next)
        guard next != query else { return }
        feed.reset()
        query = next
    }

    private func loadFilters() async {
        filterError = nil
        do {
            let result = try await api.filters()
            guard !Task.isCancelled else { return }
            if query.category == nil, query.type == nil { query.category = result.categories.first?.id }
            if !result.sorts.contains(where: { $0.key == query.sort }), let first = result.sorts.first {
                query.sort = first.key
            }
            filters = result
        } catch {
            if !Task.isCancelled { filterError = error.localizedDescription }
        }
    }

    private func request(for query: CategoryQuery) -> (Int) async throws -> CatalogPage {
        { page in try await api.category(query, page: page) }
    }

    private func reload(_ selected: CategoryQuery) async {
        await feed.load(replacing: true, request: request(for: selected))
    }
}
