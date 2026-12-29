abstract W(Int) from Int {
    public function toString() return "W" + this;
}
class Main {
    static function show(x:Dynamic) return Std.string(x);
    static function main() {
        
        var v:W = 7;
        Sys.println(show(v));
    }
}
