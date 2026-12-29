@:generic class Store<T> {
    public function new() {}
    public static var count = 1;
}
class Main {
    static function main() { var s = new Store<Int>(); }
}
