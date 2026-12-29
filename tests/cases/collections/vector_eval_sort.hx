class Main {
    static function main() {
        for (a in [[], [1], [2, 1]]) {
            var v = haxe.ds.Vector.fromArrayCopy(a);
            try v.sort((x, y) -> x - y) catch (e:Dynamic) trace(e, v.toArray());
        }
    }
}
