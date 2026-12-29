@:build(M.run())
abstract Amount<T>(Array<T>) {
    public inline function new(x:T) { this = [x]; }
    public function get() return this[0];
}
class Main {
    static function main() Sys.println(new Amount<Int>(4).get());
}
