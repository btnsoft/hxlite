abstract Box<T>(Array<T>) {
    public function new(v:T) this = [v];
    public function get() return this[0];
    @:from public static function widen(b:Box<Int>):Box<Float> return new Box(b.get() + 0.5);
    @:op(-A) public static function negateFloat(b:Box<Float>):Box<Float> return new Box(-b.get());
    @:op(-A) public static function negateInt(b:Box<Int>):Box<Int> return new Box(-b.get() * 10);
}

class Main {
    static function main() {
        trace((-new Box(1)).get());
        trace((-new Box(1.5)).get());
    }
}
