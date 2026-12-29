interface Left { public function a():Int; }
interface Right { public function b():Int; }
class OnlyLeft implements Left { public function new() {} public function a() return 40; }
class Both extends OnlyLeft implements Right { public function b() return 2; }
@:build(Hook.build())
class Main {
    static function total<T:((Left & Right))>(v:T):Int return v.a()+v.b();
    static function main() Sys.println(total(new OnlyLeft()));
}
