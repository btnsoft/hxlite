@:generic class Holder<T> {
    public function new(value:T) {}
}
class View<T> {
    public function new(value:Holder<T>) {}
}
class Main {
    static function main() {
        var x:Holder<Dynamic> = new Holder(1);
    }
}
