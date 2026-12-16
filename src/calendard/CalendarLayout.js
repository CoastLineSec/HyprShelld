.pragma library

function dateKey(date) {
    return String(date.getFullYear()).padStart(4, "0") + "-"
        + String(date.getMonth() + 1).padStart(2, "0") + "-" + String(date.getDate()).padStart(2, "0");
}

function dateFromKey(key) {
    const parts = key.split("-").map(Number);
    const date = new Date(2000, 0, 1, 12);
    date.setFullYear(parts[0], parts[1] - 1, parts[2]);
    return date;
}

function addDays(date, count) {
    const result = new Date(date);
    result.setDate(result.getDate() + count);
    return result;
}

function midnight(date) {
    const result = new Date(date);
    result.setHours(0, 0, 0, 0);
    return result;
}

function sameWallTime(left, right) {
    return left.getFullYear() === right.getFullYear() && left.getMonth() === right.getMonth()
        && left.getDate() === right.getDate() && left.getHours() === right.getHours()
        && left.getMinutes() === right.getMinutes() && left.getSeconds() === right.getSeconds()
        && left.getMilliseconds() === right.getMilliseconds();
}

function shiftedWallTime(date, days, minutes) {
    const wall = new Date(Date.UTC(date.getFullYear(), date.getMonth(), date.getDate() + days,
        date.getHours(), date.getMinutes() + minutes, date.getSeconds(), date.getMilliseconds()));
    const result = new Date(2000, 0, 1);
    result.setFullYear(wall.getUTCFullYear(), wall.getUTCMonth(), wall.getUTCDate());
    result.setHours(wall.getUTCHours(), wall.getUTCMinutes(), wall.getUTCSeconds(), wall.getUTCMilliseconds());
    if (result.getFullYear() !== wall.getUTCFullYear() || result.getMonth() !== wall.getUTCMonth()
            || result.getDate() !== wall.getUTCDate() || result.getHours() !== wall.getUTCHours()
            || result.getMinutes() !== wall.getUTCMinutes() || result.getFullYear() < 1900 || result.getFullYear() > 9999)
        return null;
    const offsets = [new Date(result.getTime() - 36 * 3600000).getTimezoneOffset(),
        new Date(result.getTime() + 36 * 3600000).getTimezoneOffset()];
    for (const offset of offsets) {
        const alternative = new Date(result.getTime() + (offset - result.getTimezoneOffset()) * 60000);
        if (alternative.getTime() !== result.getTime() && sameWallTime(result, alternative))
            return null;
    }
    return result;
}

function weekStart(date, firstDay) {
    return addDays(date, -((date.getDay() - firstDay % 7 + 7) % 7));
}

function containsDay(event, key) {
    if (event.allDay)
        return event.startDate <= key && key < event.endDate;
    const start = midnight(dateFromKey(key));
    const end = addDays(start, 1);
    return new Date(event.start).getTime() < end.getTime()
        && new Date(event.end).getTime() > start.getTime();
}

function eventOrder(left, right) {
    if (!!left.allDay !== !!right.allDay)
        return left.allDay ? -1 : 1;
    const delta = left.allDay ? left.startDate.localeCompare(right.startDate)
        : new Date(left.start).getTime() - new Date(right.start).getTime();
    return delta || String(left.title).localeCompare(String(right.title))
        || String(left.key).localeCompare(String(right.key));
}

function eventsForDay(events, key) {
    return events.filter(event => containsDay(event, key)).sort(eventOrder);
}

function matches(event, query) {
    const words = query.trim().toLocaleLowerCase().split(/\s+/).filter(word => word.length);
    const text = [event.title, event.location, event.sourceName]
        .map(value => String(value || "")).join("\n").toLocaleLowerCase();
    return words.every(word => text.indexOf(word) >= 0);
}

// These are presentation segments of already-expanded native occurrences, not recurrence expansion.
function timedSegments(events, start, dayCount, minimumMinutes) {
    const result = [];
    for (let day = 0; day < dayCount; ++day) {
        const date = midnight(addDays(start, day));
        const end = addDays(date, 1);
        const segments = events.filter(event => !event.allDay && containsDay(event, dateKey(date))).map(event => {
            const begin = new Date(event.start);
            const finish = new Date(event.end);
            const first = begin <= date ? 0 : begin.getHours() * 60 + begin.getMinutes() + begin.getSeconds() / 60;
            const last = finish >= end ? 1440 : finish.getHours() * 60 + finish.getMinutes() + finish.getSeconds() / 60;
            // During a fall-back hour the real interval can be positive while wall-clock positions reverse.
            const visualStart = Math.min(first, 1440 - minimumMinutes);
            const visualEnd = Math.min(1440, Math.max(last, visualStart + minimumMinutes));
            return {event: event, day: day, startMinute: first, endMinute: last,
                visualStart: visualStart, visualEnd: visualEnd, column: 0, columns: 1,
                continuesBefore: begin < date, continuesAfter: finish > end};
        }).sort((a, b) => a.visualStart - b.visualStart || b.visualEnd - a.visualEnd || eventOrder(a.event, b.event));
        let cluster = [];
        let columnEnds = [];
        let clusterEnd = -1;
        function finishCluster() {
            for (const item of cluster) {
                item.columns = columnEnds.length;
                result.push(item);
            }
            cluster = [];
            columnEnds = [];
        }
        for (const segment of segments) {
            if (segment.visualStart >= clusterEnd && cluster.length)
                finishCluster();
            let column = columnEnds.findIndex(value => value <= segment.visualStart);
            if (column < 0)
                column = columnEnds.length;
            columnEnds[column] = segment.visualEnd;
            segment.column = column;
            cluster.push(segment);
            clusterEnd = Math.max(clusterEnd, segment.visualEnd);
        }
        finishCluster();
    }
    return result;
}

function allDaySegments(events, start, dayCount) {
    const keys = [];
    for (let day = 0; day <= dayCount; ++day)
        keys.push(dateKey(addDays(start, day)));
    const spans = events.filter(event => event.allDay && event.startDate <= keys[dayCount - 1] && event.endDate > keys[0])
        .map(event => {
            let first = 0;
            while (first < dayCount && keys[first] < event.startDate)
                ++first;
            let last = first + 1;
            while (last < dayCount && keys[last] < event.endDate)
                ++last;
            return {event: event, day: first, span: last - first, lane: 0,
                continuesBefore: event.startDate < keys[0], continuesAfter: event.endDate > keys[dayCount]};
        }).sort((a, b) => a.day - b.day || b.span - a.span || eventOrder(a.event, b.event));
    const laneEnds = [];
    for (const span of spans) {
        let lane = laneEnds.findIndex(end => end <= span.day);
        if (lane < 0)
            lane = laneEnds.length;
        laneEnds[lane] = span.day + span.span;
        span.lane = lane;
    }
    return spans;
}

function agendaGroups(events, start, dayCount, query) {
    const matching = events.filter(event => matches(event, query));
    const groups = [];
    for (let day = 0; day < dayCount; ++day) {
        const date = addDays(start, day);
        const key = dateKey(date);
        const entries = eventsForDay(matching, key);
        if (entries.length)
            groups.push({date: date, key: key, events: entries});
    }
    return groups;
}

function agendaRows(events, start, dayCount, query) {
    const first = dateKey(start);
    const end = midnight(addDays(start, dayCount));
    const last = dateKey(addDays(start, dayCount - 1));
    const filtered = events.filter(event => matches(event, query) && (event.allDay
        ? event.startDate <= last && event.endDate > first
        : new Date(event.start) < end && new Date(event.end) > midnight(start)));
    const rows = filtered.map(event => ({event: event, key: event.allDay
        ? (event.startDate < first ? first : event.startDate)
        : dateKey(new Date(Math.max(new Date(event.start).getTime(), midnight(start).getTime())))}));
    rows.sort((a, b) => a.key.localeCompare(b.key) || eventOrder(a.event, b.event));
    for (let index = 0; index < rows.length; ++index)
        rows[index].heading = index === 0 || rows[index].key !== rows[index - 1].key;
    return rows;
}

function eventsInRange(events, start, dayCount) {
    const first = dateKey(start);
    const end = midnight(addDays(start, dayCount));
    const last = dateKey(addDays(start, dayCount - 1));
    return events.filter(event => event.allDay ? event.startDate <= last && event.endDate > first
        : new Date(event.start) < end && new Date(event.end) > midnight(start));
}
