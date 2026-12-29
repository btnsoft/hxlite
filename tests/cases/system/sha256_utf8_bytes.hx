import haxe.io.Bytes;
import haxe.crypto.Sha256;
class Main {
    static function main() {
        var bytes = Bytes.ofString("é");
        Sys.println(bytes.toHex());
        Sys.println(Sha256.make(bytes).toHex());
    }
}
