class Counter {
    public var value(default, null):Int;
    public function new(x:Int) value = x;
    public function add(x:Int) value += x;
}
class Main {
    static function main() {
        var c = new Counter(3);
        c.add(2);
        Sys.println(c.value);
    }
}
