abstract Wrapped(Int) to Int {
    public inline function new(value:Int) {
        this = value;
    }
}
class Main {
    static function main() {
        static var item = new Wrapped(5);
        Sys.println(item);
    }
}
