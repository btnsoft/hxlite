@:generic class Holder<T> {
    public function new(value:T) {}
}
class View<T> {
    public function new(value:Holder<T>) {}
}
class Main {
    static function main() {
        new View<Int>(new Holder(null));
        var x:Holder<Int> = new Holder(1);
        Sys.println(x != null);
    }
}
