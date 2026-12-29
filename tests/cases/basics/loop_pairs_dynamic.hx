class Main {
    static function main() {
        var list:Array<Dynamic> = [{x: "a"}, {x: 2}];
        for (i => e in list) {
            var text:String = i == 0 ? e.x : "none";
            var any:Int = i == 1 ? e.x : 0;
            trace(text, any);
        }
        var map:Map<String, Dynamic> = ["k" => {n: 1.5}];
        for (k => v in map) {
            var n:Float = v.n;
            var s:String = Std.string(v.n);
            trace(k, n, s);
        }
    }
}
