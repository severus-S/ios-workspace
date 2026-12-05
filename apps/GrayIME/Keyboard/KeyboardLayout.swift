import UIKit

enum KeyboardMode {
    case chinese, english, symbols

    func keys(globe: Bool, shifted: Bool, returnLabel: String) -> [[KeySpec]] {
        let erase = KeySpec("删除", .delete, symbol: "delete.left", style: .utility)
        let enter = KeySpec(returnLabel, .enter, symbol: "return", style: .action)
        let space = KeySpec("空格", .space, width: 2)
        switch self {
        case .chinese:
            return [
                [KeySpec("123", .symbols, style: .utility), KeySpec("，。？！", .symbols, style: .utility),
                 KeySpec("ABC", .digit("2")), KeySpec("DEF", .digit("3")), erase],
                [KeySpec("#@¥", .symbols, style: .utility), KeySpec("GHI", .digit("4")),
                 KeySpec("JKL", .digit("5")), KeySpec("MNO", .digit("6")),
                 KeySpec("^^", .symbols, style: .utility)],
                [KeySpec("ABC", .english, style: .utility), KeySpec("PQRS", .digit("7")),
                 KeySpec("TUV", .digit("8")), KeySpec("WXYZ", .digit("9")), enter],
                [KeySpec("选拼音", .pinyin, style: .utility), space]
            ]
        case .english:
            let globeKey = KeySpec("切换键盘", .globe, symbol: "globe", style: .utility)
            let bottom = (globe ? [globeKey] : []) +
                [KeySpec("123", .symbols, style: .utility), KeySpec("中", .chinese, style: .utility),
                 space, KeySpec(returnLabel, .enter, style: .action)]
            return [
                letters("qwertyuiop", shifted: shifted),
                letters("asdfghjkl", shifted: shifted),
                [KeySpec("大写", .shift, symbol: shifted ? "shift.fill" : "shift", style: .utility)]
                    + letters("zxcvbnm", shifted: shifted) + [erase],
                bottom
            ]
        case .symbols:
            let globeKey = KeySpec("切换键盘", .globe, symbol: "globe", style: .utility)
            let bottom = (globe ? [globeKey] : []) +
                [KeySpec("中", .chinese, style: .utility), KeySpec("ABC", .english, style: .utility),
                 space, KeySpec(returnLabel, .enter, style: .action)]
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
