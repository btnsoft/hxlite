@:generic class Store<T> {
    public function new() {}
    public function save(v:T) {
        static var captured = v;
        return captured;
    }
}
class Main {
    static function main() Sys.println(new Store<Int>().save(2));
}
