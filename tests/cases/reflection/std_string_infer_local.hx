abstract W(Int) from Int {
    public function toString() return "W" + this;
}
class Main {
    
    static function main() {
        function show(x) return Std.string(x);
        var v:W = 7;
        Sys.println(show(v));
    }
}
