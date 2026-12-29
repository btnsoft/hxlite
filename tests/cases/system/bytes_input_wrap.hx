class Main {
    static function main() {
        var b = haxe.io.Bytes.ofHex("ff02");
        for (pair in [[1, 2147483647], [2147483647, 1], [1, 3], [-1, 1]]) {
            try {
                var i = new haxe.io.BytesInput(b, pair[0], pair[1]);
                trace(i.length, i.readByte());
            } catch (e:Dynamic) trace(e);
        }
    }
}
