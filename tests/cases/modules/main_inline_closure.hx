class Other {
    public static extern inline function main():Void Sys.println("hidden");
}
class Main {
    static function main() {
        var method = Other.main;
        method();
    }
}
