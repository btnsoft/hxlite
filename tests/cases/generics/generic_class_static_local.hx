@:generic class Store<T> {
    public function new() {}
    public function save(v:T) {
        static var seen = new Array<T>();
        seen.push(v);
        return seen;
    }
}
class Main {
    static function main() {
        var first = new Store<Int>();
        Sys.println(first.save(4));
        Sys.println(new Store<String>().save("a"));
        Sys.println(first.save(5));
    }
}
