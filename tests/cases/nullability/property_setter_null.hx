class Main {
    public var n(get,set):Int;
    var value = 0;
    public function new() {}
    function get_n():Int return value;
    function set_n(x:Null<Int>):Int return value = x == null ? -1 : x;
    static function main() {
        var p = new Main();
        p.n = null;
        Sys.println(p.n);
    }
}
