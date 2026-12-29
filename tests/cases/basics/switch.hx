class Main {
    static function main() {
        var k = 3;
        var z = switch (k) {
            case 1, 3: "odd";
            case 2: "even";
            default: "other";
        };
        Sys.println(z);
    }
}
