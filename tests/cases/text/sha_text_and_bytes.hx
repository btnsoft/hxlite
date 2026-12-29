import haxe.crypto.Sha224;
import haxe.crypto.Sha256;
import haxe.io.Bytes;

class Main {
    static function main() {
        var inputs = [
            "",
            "abc",
            "é",
            "Ş",
            "İstanbul",
            "😀",
            "中日",
            "é",
            "a\x00b",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
            "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",
            "éééééééééééééééééééééééééééé",
            "éééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééééé",
            "🎯ş"
        ];
        for (text in inputs) {
            var bytes = Bytes.ofString(text);
            var a = Sha224.encode(text);
            var b = Sha256.encode(text);
            if (a != Sha224.make(bytes).toHex() || b != Sha256.make(bytes).toHex())
                throw "String and byte digests differ";
            Sys.println(a + " " + b);
        }
    }
}
