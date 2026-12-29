enum Flag { On; Off; }
class Main {
    static function main() {
        var f:Flag = On;
        var b = switch f { case On: true; };
        Sys.println(b);
    }
}
