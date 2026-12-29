@:generic class Box<T> {
    public function new(x:T) {}
}
class Main {
    static function main() {
        var unknown = new Box(null);
    }
}
