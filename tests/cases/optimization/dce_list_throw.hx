class Main {
    static function main() {
        var l = new List<Int>();
        l.push(3);
        try throw l catch (e:Dynamic) trace(e);
    }
}
