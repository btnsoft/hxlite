class Main {
    static function op():Void {}
    static function main() {
        inline function f():Int return cast op();
        Sys.println(f());
    }
}
