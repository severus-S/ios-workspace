import Foundation

struct Album: Codable, Hashable, Identifiable, Sendable {
    let id: Int64
    let title: String
    let author: String?
    let teller: String?
    let coverUrl: String?
    let count: Int?
    let status: Int?
    let updatedAt: Int64?
    let available: Bool?
    let cat: String?
    let catId: Int?
    let type: String?
    let typeId: Int?
    let intro: String?
    let synopsis: String?
    let description: String?
    let playCount: Int64?
    let recommendAt: Int64?
    let creatorType: Int?
    let creatorId: Int64?
    let auditStatus: String?
    let shelfStatus: String?
    let pendingChapterCount: Int?
    let uploader: String?
    let uploaderId: Int64?
    let uploaderAvatar: String?
    let uploaderAnonymous: Bool?
    let anonymous: Bool?
    let detail: String?

    var artwork: URL? {
        guard let coverUrl, let url = URL(string: coverUrl), url.scheme == "https" else { return nil }
        return url
    }

    var summary: String? {
        [synopsis, intro, description].compactMap { $0?.nilIfBlank }.first
    }

    var statusLabel: String? {
        switch status {
        case 0: "已完结"
        case 1: "连载中"
        default: nil
        }
    }

    var credits: String {
        [author?.nilIfBlank, teller?.nilIfBlank].compactMap { $0 }.joined(separator: " · ")
    }
}

struct Chapter: Decodable, Identifiable, Sendable {
    let id: Int64
    let index: Int
    let title: String
    let duration: Int?
    let creatorType: Int?
    let creatorId: Int64?
}

enum RankSection: String, CaseIterable, Identifiable, Sendable {
    case recommend, latest, hot, serial, storytelling

    var id: Self { self }
    var title: String {
        switch self {
        case .recommend: "推荐"
        case .latest: "最新"
        case .hot: "热门"
        case .serial: "连载"
        case .storytelling: "评书"
        }
    }
}

struct Filters: Decodable, Sendable {
    struct TypeOption: Decodable, Identifiable, Sendable {
        let id: Int
        let name: String
    }

    struct Category: Decodable, Identifiable, Sendable {
        let id: Int
        let name: String
        let types: [TypeOption]?
    }

    struct Option<Key: Decodable & Hashable & Sendable>: Decodable, Identifiable, Sendable {
        let key: Key
        let name: String
        var id: Key { key }
    }

    let categories: [Category]
    let sorts: [Option<String>]
    let statuses: [Option<Int>]
}

struct CategoryQuery: Hashable, Sendable {
    var category: Int?
    var type: Int?
    var sort = "comprehensive"
    var status: Int?
}

struct CatalogPage: Sendable {
    let albums: [Album]
    let hasMore: Bool
}

extension String {
    var nilIfBlank: String? {
        let trimmed = trimmingCharacters(in: .whitespacesAndNewlines)
        return trimmed.isEmpty ? nil : trimmed
    }
}
