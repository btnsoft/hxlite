abstract Count(Int) from Bool {}
class Main {
    static function visit(?n:Count, ?other:Int) {}
    static function main() {
        visit(42);
        var unrelated:Int = "later";
    }
}
