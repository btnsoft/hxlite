class Box {
    public var n:Int = 2;
    public function new(skip:Bool) {
        if (skip) return;
        n = 40;
    }
}
class Main {
    static function main() {
        var a = inline new Box(true);
        var b = inline new Box(false);
        Sys.println(a.n + b.n);
        for (s in [".", "..", "assets/start.png"]) {
            var p = new haxe.io.Path(s);
            Sys.println(p.dir + "|" + p.file);
        }
    }
}
