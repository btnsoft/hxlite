abstract Box<T>(Array<T>) {
    public inline function new(x:T) this = [x];
    public inline function wrap():View<T> return new View(this);
}
class View<T> {
    public var value:T;
    public inline function new(data:Array<T>) value = data[0];
}
class Main {
    static function main() {
        var v = new Box<Int>(42).wrap();
        Sys.println(v.value);
    }
}
