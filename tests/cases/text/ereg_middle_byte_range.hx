class Main {
    static function main() {
        var r = ~/./;
        for (at in 0...4) {
            trace(r.matchSub("😀a", at, 1), haxe.io.Bytes.ofString(r.matched(0)).toHex());
        }
        r.matchSub("😀a", 4, 1);
        trace(r.matchedPos().pos, r.matchedPos().len, r.matched(0));
        trace(r.map("xy", it -> it.matched(0)));
        try trace(r.matched(0)) catch (e:Dynamic) trace(e);
    }
}
