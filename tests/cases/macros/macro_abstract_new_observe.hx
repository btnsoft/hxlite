@:build(M.run())
abstract Amount(Int) {
    public inline function new(x:Int) this = x+1;
    public function get() return this;
}
class Main {
    static function main() Sys.println(new Amount(4).get());
}
