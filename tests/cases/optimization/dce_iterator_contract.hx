class Main {
    static function main() {
        var it = new IntIterator(1, 3);
        var i:Iterator<Int> = it;
        var d:Dynamic = it;
        trace(i.next(), d.hasNext != null, d.next != null);
    }
}
