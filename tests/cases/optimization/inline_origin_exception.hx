import haxe.Exception;
class Main {
    static inline function fail() throw new Exception("broken");
    static function plain() throw new Exception("plain");
    static function main() {
        try fail() catch (e:Exception) Sys.println(e.stack.copy());
        try plain() catch (e:Exception) Sys.println(e.stack.copy());
        try inline plain() catch (e:Exception) Sys.println(e.stack.copy());
    }
}
