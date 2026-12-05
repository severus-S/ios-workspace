import UIKit

enum KeyboardMode {
    case chinese, english, symbols

    func keys(globe: Bool, shifted: Bool, returnLabel: String) -> [[KeySpec]] {
        let globeKey = KeySpec("切换键盘", .globe, symbol: "globe", width: 0.86, style: .utility)
        let erase = KeySpec("删除", .delete, symbol: "delete.left", width: 1.05, style: .utility)
        let enter = KeySpec(returnLabel, .enter, width: 1.34, style: .action)
        let space = KeySpec("空格", .space, width: 2.15)
        var bottom: [KeySpec] = globe ? [globeKey] : []
        switch self {
        case .chinese:
            bottom += [
                KeySpec("ABC", .english, width: 0.88, style: .utility), space,
                KeySpec("，", .insert("，"), width: 0.8), enter
            ]
            return [
                [KeySpec("1", .symbols, subtitle: "符号", style: .utility),
                 KeySpec("2", .digit("2"), subtitle: "ABC"), KeySpec("3", .digit("3"), subtitle: "DEF"), erase],
                [KeySpec("4", .digit("4"), subtitle: "GHI"), KeySpec("5", .digit("5"), subtitle: "JKL"),
                 KeySpec("6", .digit("6"), subtitle: "MNO"), KeySpec("。", .insert("。"), width: 1.05, style: .utility)],
                [KeySpec("7", .digit("7"), subtitle: "PQRS"), KeySpec("8", .digit("8"), subtitle: "TUV"),
                 KeySpec("9", .digit("9"), subtitle: "WXYZ"), KeySpec("0", .space, subtitle: "空格", width: 1.05, style: .utility)],
                bottom
            ]
        case .english:
            bottom += [KeySpec("123", .symbols, style: .utility), KeySpec("中", .chinese, style: .utility), space, enter]
            return [
                letters("qwertyuiop", shifted: shifted),
                letters("asdfghjkl", shifted: shifted),
                [KeySpec("大写", .shift, symbol: shifted ? "shift.fill" : "shift", width: 1.3, style: .utility)]
                    + letters("zxcvbnm", shifted: shifted) + [erase],
                bottom
            ]
        case .symbols:
            bottom += [KeySpec("中", .chinese, style: .utility), KeySpec("ABC", .english, style: .utility), space, enter]
            return [
                letters("1234567890", shifted: false),
                letters("，。！？、：；（）", shifted: false),
                letters("@#%&+-/_.", shifted: false) + [erase],
                bottom
            ]
        }
    }

    private func letters(_ text: String, shifted: Bool) -> [KeySpec] {
        (shifted ? text.uppercased() : text).map { KeySpec(String($0), .insert(String($0))) }
    }
}
