abstract Outer(Inner) from Int to Int {}
abstract Inner(Outer) from Int to Int {}
class Main {
    static function main() {
        var item:Outer = 2;
    }
}
