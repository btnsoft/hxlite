abstract Box<T>(Array<T>) {
    public inline function new(x:T) this = [x];
    public inline function wrap():View<T> return new View(this);
}
class View<T> {
    public inline function new(data:Int) {}
}
class Main {
    static function main() {
        var v = new Box<Int>(42).wrap();
    }
}
