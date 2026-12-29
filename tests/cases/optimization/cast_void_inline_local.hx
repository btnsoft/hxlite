class Main {
    static function op():Void {}
    static function main() {
        inline function f():Int { var x:Int = cast op(); return x; }
        f();
    }
}
