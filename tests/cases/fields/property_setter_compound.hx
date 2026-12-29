class Main {
    public var n(get,set):Int;
    var value = 1;
    public function new() {}
    function get_n():Int return value;
    function set_n(x:Dynamic):Int return value = Std.int(x);
    static function main() {
        var p = new Main();
        p.n += 2.5;
    }
}
