import Foundation
import Security

actor APIClient {
    enum Failure: LocalizedError {
        case invalidResponse, unavailable, loginRequired, verificationRequired, storage, server(String)
        var errorDescription: String? {
            switch self {
            case .invalidResponse: "喜马拉雅返回了无法读取的数据。"
            case .unavailable: "喜马拉雅未提供可播放的音频。"
            case .loginRequired: "请在「账号」中登录喜马拉雅；如果已登录，请更新登录状态。"
            case .verificationRequired: "喜马拉雅没有放行本次网页请求（407）。这并不表示账号已退出。"
            case .storage: "无法安全保存登录状态，请重试。"
            case .server(let message): message
            }
        }
    }

    private let origin = URL(string: "https://www.ximalaya.com")!
    private var session: URLSession
    private var chapterCache: [Int64: [Chapter]] = [:]
    private var generation = UUID()

    init() {
        session = Self.makeSession(cookies: WebLoginKeychain.read())
    }

    private static func makeSession(cookies: [HTTPCookie]) -> URLSession {
        let config = URLSessionConfiguration.ephemeral
        config.urlCache = nil
        for cookie in cookies { config.httpCookieStorage?.setCookie(cookie) }
        return URLSession(configuration: config)
    }

    var hasSavedLogin: Bool { !WebLoginKeychain.read().isEmpty }

    func useLogin(_ cookies: [HTTPCookie]) async throws {
        let scoped = cookies.filter {
            let domain = $0.domain.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "."))
            return domain == "ximalaya.com" || domain.hasSuffix(".ximalaya.com")
        }
        guard !scoped.isEmpty else { throw Failure.loginRequired }
        let candidate = Self.makeSession(cookies: scoped)
        do {
            _ = try await request("my/getCurrentUserInfo", using: candidate)
            try Task.checkCancellation()
            try WebLoginKeychain.write(candidate.configuration.httpCookieStorage?.cookies ?? scoped)
        } catch {
            candidate.invalidateAndCancel()
            throw error
        }
        session.invalidateAndCancel()
        session = candidate
        clearChapterCache()
    }

    /// Use a separate cookie jar until the user confirms the QR on their phone.
    func scanLogin(show: @Sendable (Data) async -> Void) async throws {
        let candidate = Self.makeSession(cookies: [])
        defer { candidate.finishTasksAndInvalidate() }
        let passport = URL(string: "https://passport.ximalaya.com/web/qrCode")!
        let url = passport.appending(path: "gen").appending(queryItems: [
            .init(name: "level", value: "L"), .init(name: "source", value: "ximalaya-web")
        ])
        let info = try await json(url, using: candidate)
        guard info["ret"] as? Int == 0, let id = info["qrId"] as? String,
              !id.isEmpty, id.allSatisfy({ $0.isLetter || $0.isNumber || $0 == "-" || $0 == "_" }),
              let image = info["img"] as? String, let bytes = Data(base64Encoded: image) else {
            throw Failure.server("无法获取登录二维码。")
        }
        await show(bytes)
        let deadline = Date().addingTimeInterval(180)
        while Date() < deadline {
            try await Task.sleep(for: .seconds(2))
            let check = passport.appending(path: "check/\(id)/\(Int64(Date().timeIntervalSince1970 * 1000))")
            let response = try await json(check, using: candidate)
            let cookies = candidate.configuration.httpCookieStorage?.cookies ?? []
            if response["ret"] as? Int == 0, cookies.contains(where: { $0.name == "1&_token" && !$0.value.isEmpty }) {
                try Task.checkCancellation()
                try await useLogin(cookies)
                return
            }
        }
        throw Failure.server("二维码已过期，请重新获取。")
    }

    private func json(_ url: URL, using session: URLSession, referer: URL? = nil, playback: Bool = false) async throws -> Object {
        var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
        req.setValue(referer?.absoluteString, forHTTPHeaderField: "Referer")
        if playback {
            req.setValue("ting_6.7.9(GM1900,Android29)", forHTTPHeaderField: "User-Agent")
            req.setValue("application/json, text/plain, */*", forHTTPHeaderField: "Accept")
            guard let signature = XimalayaPlaybackCodec.sign() else { throw Failure.unavailable }
            req.setValue(signature, forHTTPHeaderField: "xm-sign")
        }
        let (bytes, response) = try await session.data(for: req)
        guard let http = response as? HTTPURLResponse else { throw Failure.invalidResponse }
        guard (200..<300).contains(http.statusCode) else { throw Failure.server("喜马拉雅请求失败（HTTP \(http.statusCode)）。") }
        guard let data = try JSONSerialization.jsonObject(with: bytes) as? Object else { throw Failure.invalidResponse }
        return data
    }

    func clearChapterCache() {
        generation = UUID()
        chapterCache.removeAll()
    }

    func logout() throws {
        try WebLoginKeychain.clear()
        session.invalidateAndCancel()
        session = Self.makeSession(cookies: [])
        clearChapterCache()
    }

    private typealias Object = [String: Any]

    private func request(_ path: String, _ parameters: [String: String] = [:], using candidate: URLSession? = nil) async throws -> Object {
        let url = origin.appending(path: "revision/" + path)
            .appending(queryItems: parameters.map { URLQueryItem(name: $0.key, value: $0.value) })
        var request = URLRequest(url: url, timeoutInterval: 20)
        request.setValue(origin.absoluteString + "/", forHTTPHeaderField: "Referer")
        let (bytes, response) = try await (candidate ?? session).data(for: request)
        guard let http = response as? HTTPURLResponse else { throw Failure.invalidResponse }
        if http.statusCode == 401 { throw Failure.loginRequired }
        guard (200..<300).contains(http.statusCode) else { throw Failure.server("喜马拉雅请求失败（HTTP \(http.statusCode)）。") }
        guard let result = try JSONSerialization.jsonObject(with: bytes) as? Object else { throw Failure.invalidResponse }
        if result["ret"] as? Int == 401 || result["isNeedLogin"] as? Bool == true { throw Failure.loginRequired }
        if result["ret"] as? Int == 407 {
            throw Failure.verificationRequired
        }
        guard result["ret"] as? Int == 200 else {
            throw Failure.server(result["msg"] as? String ?? "喜马拉雅未接受请求。")
        }
        guard let data = result["data"] as? Object else { throw Failure.invalidResponse }
        return data
    }

    private func albumRow(_ item: Object, id: Int64? = nil) throws -> Album {
        guard let albumID = id ?? (item["albumId"] as? NSNumber)?.int64Value ?? (item["id"] as? NSNumber)?.int64Value,
              let title = (item["title"] ?? item["albumTitle"]) as? String else { throw Failure.invalidResponse }
        var cover = (item["cover_path"] ?? item["coverPath"] ?? item["cover"]) as? String
        if let path = cover, path.hasPrefix("//") { cover = "https:" + path }
        return Album(id: albumID, title: title, author: nil, teller: (item["nickname"] ?? item["anchorName"]) as? String,
                     coverUrl: cover, count: (item["tracks"] ?? item["trackCount"]) as? Int,
                     status: nil, updatedAt: nil, available: nil, cat: (item["category_title"] ?? item["categoryTitle"]) as? String,
                     catId: nil, type: nil, typeId: nil, intro: (item["intro"] ?? item["shortIntro"]) as? String,
                     synopsis: nil, description: nil, playCount: ((item["play"] ?? item["playCount"]) as? NSNumber)?.int64Value,
                     recommendAt: nil, creatorType: nil, creatorId: nil, auditStatus: nil, shelfStatus: nil,
                     pendingChapterCount: nil, uploader: nil, uploaderId: nil, uploaderAvatar: nil, uploaderAnonymous: nil,
                     anonymous: nil, detail: nil)
    }

    func search(_ keyword: String, page: Int) async throws -> CatalogPage {
        let data = try await request("search", ["core": "album", "kw": keyword, "page": String(page), "rows": "30"])
        guard let result = data["result"] as? Object, let response = result["response"] as? Object,
              let rows = response["docs"] as? [Object], let pages = response["totalPage"] as? Int else { throw Failure.invalidResponse }
        return try CatalogPage(albums: rows.map { try albumRow($0) }, hasMore: page < pages)
    }

    func album(_ id: Int64) async throws -> Album {
        let data = try await request("album/v1/simple", ["albumId": String(id)])
        guard let row = data["albumPageMainInfo"] as? Object else { throw Failure.invalidResponse }
        return try albumRow(row, id: id)
    }

    private let sections = ["youshengshu", "xiangsheng", "yinyue"]
    func filters() async throws -> Filters {
        Filters(categories: ["有声书", "相声评书", "音乐"].enumerated().map { .init(id: $0.offset, name: $0.element, types: nil) },
                sorts: [.init(key: "0", name: "综合")], statuses: [])
    }

    func category(_ query: CategoryQuery, page: Int) async throws -> CatalogPage {
        let index = query.category ?? 0
        guard sections.indices.contains(index) else { throw Failure.invalidResponse }
        return try await browse(sections[index], page: page)
    }

    func rank(_ section: RankSection, page: Int) async throws -> CatalogPage {
        try await browse(section.rawValue, page: page)
    }

    private func browse(_ category: String, page: Int) async throws -> CatalogPage {
        let data = try await request("category/queryCategoryPageAlbums", ["category": category, "sort": "0", "page": String(page), "perPage": "50"])
        guard let rows = data["albums"] as? [Object], let total = data["total"] as? Int,
              let size = data["pageSize"] as? Int else { throw Failure.invalidResponse }
        return try CatalogPage(albums: rows.map { try albumRow($0) }, hasMore: !rows.isEmpty && page * size < total)
    }

    func chapters(_ id: Int64) async throws -> [Chapter] {
        if let cached = chapterCache[id] { return cached }
        let current = generation
        var chapters: [Chapter] = []
        var ids = Set<Int64>()
        var page = 1
        while true {
            try Task.checkCancellation()
            let data: Object
            do {
                data = try await request("album/v1/getTracksList", ["albumId": String(id), "pageNum": String(page), "pageSize": "30", "sort": "0"])
            } catch Failure.verificationRequired {
                do {
                    chapters = try await mobileChapters(id, generation: current)
                    break
                } catch {
                    try Task.checkCancellation()
                    guard generation == current else { throw CancellationError() }
                }
                // A publisher's public podcast feed is a separate, optional catalog.
                let url = origin.appending(path: "album/\(id).xml")
                let feedSession = URLSession(configuration: .ephemeral)
                defer { feedSession.finishTasksAndInvalidate() }
                let (bytes, response) = try await feedSession.data(from: url)
                guard generation == current else { throw CancellationError() }
                try Task.checkCancellation()
                guard let http = response as? HTTPURLResponse else { throw Failure.invalidResponse }
                if [204, 404].contains(http.statusCode) {
                    throw Failure.server("喜马拉雅未放行这张专辑的网页目录（407），也没有提供公开播客订阅。重复登录不一定能解决。")
                }
                guard http.statusCode == 200 else { throw Failure.server("公开订阅请求失败（HTTP \(http.statusCode)）。") }
                chapters = try PodcastDirectory.chapters(from: bytes)
                break
            }
            guard generation == current else { throw CancellationError() }
            guard let rows = data["tracks"] as? [Object], let total = data["trackTotalCount"] as? Int,
                  let size = data["pageSize"] as? Int, size > 0 else { throw Failure.invalidResponse }
            for row in rows {
                guard let track = (row["trackId"] as? NSNumber)?.int64Value, let title = row["title"] as? String,
                      ids.insert(track).inserted else { throw Failure.invalidResponse }
                chapters.append(Chapter(id: track, index: chapters.count + 1, title: title, duration: row["duration"] as? Int, creatorType: nil, creatorId: nil))
            }
            if page * size >= total { break }
            guard !rows.isEmpty else { throw Failure.invalidResponse }
            page += 1
        }
        if chapterCache.count >= 24, let key = chapterCache.keys.first { chapterCache.removeValue(forKey: key) }
        chapterCache[id] = chapters
        return chapters
    }

    private func mobileChapters(_ id: Int64, generation expected: UUID) async throws -> [Chapter] {
        let endpoint = URL(string: "https://mobile.ximalaya.com/mobile/v1/album/track/ts-0")!
        var chapters: [Chapter] = []
        var seen = Set<Int64>()
        var page = 1
        while true {
            try Task.checkCancellation()
            let url = endpoint.appending(queryItems: [
                .init(name: "albumId", value: String(id)), .init(name: "pageId", value: String(page)),
                .init(name: "pageSize", value: "100"), .init(name: "isAsc", value: "true")
            ])
            let result = try await json(url, using: session)
            guard generation == expected else { throw CancellationError() }
            guard result["ret"] as? Int == 0, let data = result["data"] as? Object,
                  let rows = data["list"] as? [Object], let lastPage = data["maxPageId"] as? Int else {
                throw Failure.invalidResponse
            }
            for row in rows {
                guard let track = (row["trackId"] as? NSNumber)?.int64Value, let title = row["title"] as? String,
                      seen.insert(track).inserted else { throw Failure.invalidResponse }
                chapters.append(Chapter(id: track, index: chapters.count + 1, title: title, duration: row["duration"] as? Int, creatorType: nil, creatorId: nil))
            }
            if page >= lastPage { return chapters }
            guard !rows.isEmpty else { throw Failure.invalidResponse }
            page += 1
        }
    }

    func playURL(trackID: Int64) async throws -> URL {
        if hasSavedLogin {
            do { return try await accountPlayURL(trackID: trackID) }
            catch {
                try Task.checkCancellation()
                let accountError = error
                // The web endpoint makes its own entitlement check (canPlay).
                do { return try await webPlayURL(trackID: trackID) }
                catch { throw accountError }
            }
        }
        return try await webPlayURL(trackID: trackID)
    }

    private func accountPlayURL(trackID: Int64) async throws -> URL {
        let stamp = Int64(Date().timeIntervalSince1970 * 1000)
        let endpoint = origin.appending(path: "mobile-playpage/track/v3/baseInfo/\(stamp)").appending(queryItems: [
            .init(name: "device", value: "www2"), .init(name: "trackQualityLevel", value: "2"),
            .init(name: "trackId", value: String(trackID))
        ])
        let result = try await json(endpoint, using: session, referer: origin.appending(path: "sound/\(trackID)"), playback: true)
        switch result["ret"] as? Int {
        case 0:
            guard let info = result["trackInfo"] as? Object else { throw Failure.invalidResponse }
            guard info["isAuthorized"] as? Bool == true else { throw Failure.server("当前账号未获本集播放权限。") }
            let formats = info["playUrlList"] as? [Object] ?? []
            let ordered = ["M4A_128", "MP3_64", "MP3_32"].compactMap { quality in
                formats.first { $0["type"] as? String == quality }
            } + formats
            for format in ordered {
                if let value = format["url"] as? String,
                   let decoded = XimalayaPlaybackCodec.decode(value),
                   let url = secureAudioURL(decoded) { return url }
            }
            if !formats.isEmpty { throw Failure.server("账号已获授权，但未找到有效音频地址。") }
        case 1001: throw Failure.server("喜马拉雅播放接口繁忙（1001），请稍后重试。")
        case 50: throw Failure.loginRequired
        case -3: throw Failure.unavailable
        default:
            throw Failure.server("平台未接受登录播放请求（业务码 \(result["ret"] as? Int ?? -1)）。")
        }
        throw Failure.unavailable
    }

    private func webPlayURL(trackID: Int64) async throws -> URL {
        let data = try await request("play/tracks", ["trackIds": String(trackID)])
        guard let rows = data["tracksForAudioPlay"] as? [Object],
              let row = rows.first(where: { ($0["trackId"] as? NSNumber)?.int64Value == trackID }),
              row["canPlay"] as? Bool == true, let src = row["src"] as? String,
              let url = secureAudioURL(src) else { throw Failure.unavailable }
        return url
    }

    private func secureAudioURL(_ src: String) -> URL? {
        guard var url = URLComponents(string: src), ["https", "http"].contains(url.scheme ?? ""),
              url.host != nil, url.user == nil, url.password == nil else { return nil }
        url.scheme = "https"
        return url.url
    }
}

private enum WebLoginKeychain {
    static let query: [String: Any] = [kSecClass as String: kSecClassGenericPassword,
                                       kSecAttrService as String: "TingyouFM.Ximalaya",
                                       kSecAttrAccount as String: "web-session"]
    static func read() -> [HTTPCookie] {
        var lookup = query
        lookup[kSecReturnData as String] = true
        var value: CFTypeRef?
        guard SecItemCopyMatching(lookup as CFDictionary, &value) == errSecSuccess,
              let data = value as? Data,
              let rows = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [[String: Any]] else { return [] }
        return rows.compactMap { row in
            HTTPCookie(properties: Dictionary(uniqueKeysWithValues: row.map { (HTTPCookiePropertyKey(rawValue: $0.key), $0.value) }))
        }.filter { ($0.expiresDate ?? .distantFuture) > Date() }
    }

    static func write(_ cookies: [HTTPCookie]) throws {
        let rows = cookies.compactMap { cookie in
            cookie.properties.map { properties in
                Dictionary(uniqueKeysWithValues: properties.map { key, value -> (String, Any) in
                    if let url = value as? URL { return (key.rawValue, url.absoluteString) }
                    return (key.rawValue, value)
                })
            }
        }
        let bytes = try PropertyListSerialization.data(fromPropertyList: rows, format: .binary, options: 0)
        let attrs: [String: Any] = [kSecValueData as String: bytes, kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]
        let status = SecItemUpdate(query as CFDictionary, attrs as CFDictionary)
        if status == errSecItemNotFound {
            guard SecItemAdd(query.merging(attrs) { _, new in new } as CFDictionary, nil) == errSecSuccess else { throw APIClient.Failure.storage }
        } else if status != errSecSuccess { throw APIClient.Failure.storage }
    }

    static func clear() throws {
        let status = SecItemDelete(query as CFDictionary)
        guard status == errSecSuccess || status == errSecItemNotFound else { throw APIClient.Failure.storage }
    }
}
