import haxe.io.Bytes;
class Main {
    static function hex(s:String) return Bytes.ofString(s).toHex();
    static function main() {
        for (s in ["a", "é", "éa", "日本", "b日a", "😀a"]) {
            var r = ~/b*/g;
            trace([for (v in r.split(s)) hex(v)], hex(r.replace(s, "<>")));
        }
        trace(~/^/g.split("é"), ~/^/g.replace("é", "start"));
    }
}
