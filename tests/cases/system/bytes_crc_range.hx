class Main {
    static function main() {
        var b = haxe.io.Bytes.ofHex("0102");
        for (pair in [[0, 3], [1, 3], [-1, 3], [0, 2], [2, -1]]) {
            var c = new haxe.crypto.Crc32();
            c.update(b, pair[0], pair[1]);
            trace(c.get());
        }
    }
}
