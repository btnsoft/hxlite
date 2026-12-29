enum Shape { Square; Circle(radius:Int); }
class Main {
    static function size(s:Shape):Int {
        return switch s {};
    }
    static function main() Sys.println(42);
}
