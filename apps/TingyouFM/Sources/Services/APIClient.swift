import Foundation

actor APIClient {
    private struct RankResponse: Decodable {
        let items: [Album]
        let page: Int
        let hasMore: Bool
    }

    private struct CategoryResponse: Decodable {
        let data: [Album]
        let page: Int
        let pages: Int
    }

    private struct SearchResponse: Decodable {
        let results: [Album]
        let hasMore: Bool
        let total: Int?
    }

    private struct ChaptersResponse: Decodable {
        let available: Bool?
        let chapters: [Chapter]
    }

    private struct PlayResponse: Decodable {
        let playUrl: String
    }

    private struct SearchBody: Encodable {
        let keyword: String
        let page: Int
    }

    private struct PlayBody: Encodable {
        let albumId: String
        let chapterIdx: Int
    }

    enum Failure: LocalizedError {
        case invalidResponse, unavailable, invalidPlaybackURL
        case server(Int)

        var errorDescription: String? {
            switch self {
            case .invalidResponse: "服务返回的数据暂时无法读取。"
            case .unavailable: "这张专辑暂时无法收听。"
            case .invalidPlaybackURL: "暂时无法获取有效的播放地址。"
            case .server(404): "这项内容暂时无法访问。"
            case .server(429): "请求过于频繁，请稍后重试。"
            case .server: "听友服务暂时不可用，请稍后重试。"
            }
        }
    }

    private let baseURL: URL
    private let session: URLSession
    private let decoder = JSONDecoder()
    private let encoder = JSONEncoder()
    private var chapterCache: [Int64: [Chapter]] = [:]
    private var chapterCacheOrder: [Int64] = []
    private var pendingChapters: [Int64: Task<[Chapter], Error>] = [:]
    private var cacheGeneration = UUID()

    init(baseURL: URL = URL(string: "https://tingyou.fm/listening-api")!, session: URLSession = .shared) {
        self.baseURL = baseURL
        self.session = session
        decoder.keyDecodingStrategy = .convertFromSnakeCase
        encoder.keyEncodingStrategy = .convertToSnakeCase
    }

    func rank(_ section: RankSection, page: Int) async throws -> CatalogPage {
        let result: RankResponse = try await get("rank", [
            .init(name: "section", value: section.rawValue),
            .init(name: "page", value: String(page))
        ])
        return CatalogPage(albums: result.items, hasMore: result.hasMore)
    }

    func filters() async throws -> Filters {
        try await get("filters")
    }

    func category(_ query: CategoryQuery, page: Int) async throws -> CatalogPage {
        var parameters: [URLQueryItem] = [
            .init(name: "sort", value: query.sort),
            .init(name: "page", value: String(page))
        ]
        if let type = query.type {
            parameters.append(.init(name: "type", value: String(type)))
        } else if let category = query.category {
            parameters.append(.init(name: "category", value: String(category)))
        }
        if let status = query.status {
            parameters.append(.init(name: "status", value: String(status)))
        }
        let result: CategoryResponse = try await get("category", parameters)
        return CatalogPage(albums: result.data, hasMore: result.page < result.pages)
    }

    func search(_ keyword: String, page: Int) async throws -> CatalogPage {
        let result: SearchResponse = try await post("search", SearchBody(keyword: keyword, page: page))
        return CatalogPage(albums: result.results, hasMore: result.hasMore)
    }

    func album(_ id: Int64) async throws -> Album {
        try await get("album/\(id)")
    }

    func chapters(_ id: Int64) async throws -> [Chapter] {
        if let cached = chapterCache[id] {
            touchChapterCache(id)
            return cached
        }
        if let pending = pendingChapters[id] { return try await pending.value }
        let generation = cacheGeneration
        let task = Task<[Chapter], Error> {
            let response: ChaptersResponse = try await get("chapters/\(id)")
            guard response.available != false else { throw Failure.unavailable }
            var seen = Set<Int>()
            return response.chapters.sorted { $0.index < $1.index }.filter { seen.insert($0.index).inserted }
        }
        pendingChapters[id] = task
        defer {
            if generation == cacheGeneration { pendingChapters[id] = nil }
        }
        let chapters = try await task.value
        if generation == cacheGeneration, !chapters.isEmpty {
            chapterCache[id] = chapters
            touchChapterCache(id)
            if chapterCacheOrder.count > 24 {
                chapterCache.removeValue(forKey: chapterCacheOrder.removeFirst())
            }
        }
        return chapters
    }

    func clearChapterCache() {
        cacheGeneration = UUID()
        pendingChapters.removeAll()
        chapterCache.removeAll()
        chapterCacheOrder.removeAll()
    }

    func playURL(albumID: Int64, chapterIndex: Int) async throws -> URL {
        let response: PlayResponse = try await post(
            "play", PlayBody(albumId: String(albumID), chapterIdx: chapterIndex)
        )
        guard let url = URL(string: response.playUrl, encodingInvalidCharacters: false),
              url.scheme == "https", url.host != nil, url.absoluteString == response.playUrl else {
            throw Failure.invalidPlaybackURL
        }
        return url
    }

    private func touchChapterCache(_ id: Int64) {
        chapterCacheOrder.removeAll { $0 == id }
        chapterCacheOrder.append(id)
    }

    private func get<Response: Decodable>(_ path: String, _ query: [URLQueryItem] = []) async throws -> Response {
        let endpoint = baseURL.appending(path: path)
        let url = query.isEmpty ? endpoint : endpoint.appending(queryItems: query)
        return try await send(URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20))
    }

    private func post<Response: Decodable>(_ path: String, _ body: some Encodable) async throws -> Response {
        var request = URLRequest(url: baseURL.appending(path: path), cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.httpBody = try encoder.encode(body)
        return try await send(request)
    }

    private func send<Response: Decodable>(_ request: URLRequest) async throws -> Response {
        let (data, response) = try await session.data(for: request)
        guard let http = response as? HTTPURLResponse else { throw Failure.invalidResponse }
        guard 200..<300 ~= http.statusCode else { throw Failure.server(http.statusCode) }
        do { return try decoder.decode(Response.self, from: data) }
        catch { throw Failure.invalidResponse }
    }
}
