.pragma library

// Filters and sorts trophy lists. A choice that ties keeps the list's own order.

const titleFilters = ["all", "inProgress", "completed", "notStarted"];
const titleSorts = ["recent", "progress", "name"];
const trophyFilters = ["all", "earned", "unearned"];
const trophySorts = ["game", "grade", "rarity", "recentlyEarned", "name"];
const gradeRank = { platinum: 3, gold: 2, silver: 1, bronze: 0 };

function earnedCount(title) {
    const earned = title.earned || {};
    return (earned.platinum || 0) + (earned.gold || 0) + (earned.silver || 0) + (earned.bronze || 0);
}

function titleMatches(title, filter) {
    switch (filter) {
    case "inProgress": return title.progress < 100 && (title.progress > 0 || earnedCount(title) > 0);
    case "completed": return title.progress >= 100;
    case "notStarted": return title.progress === 0 && earnedCount(title) === 0;
    default: return true;
    }
}

function arranged(list, compare, reversed) {
    const sorted = compare ? list.slice().sort(compare) : list.slice();
    return reversed ? sorted.reverse() : sorted;
}

// Each title keeps its place in the list it came from as "index", which the backend knows it by
function titles(list, filter, sort, reversed) {
    const kept = [];
    for (let i = 0; i < list.length; i++) {
        if (titleMatches(list[i], filter))
            kept.push(Object.assign({}, list[i], { index: i }));
    }
    const compare = sort === "progress" ? (a, b) => b.progress - a.progress
                  : sort === "name" ? (a, b) => a.name.localeCompare(b.name)
                  : null;
    return arranged(kept, compare, reversed);
}

function rate(trophy) {
    return trophy.earnedRate === undefined ? 101 : trophy.earnedRate;
}

function trophies(list, group, filter, sort, reversed) {
    const kept = list.filter(trophy => (!group || trophy.group === group)
        && (filter === "earned" ? trophy.earned : filter === "unearned" ? !trophy.earned : true));
    const compare = sort === "grade" ? (a, b) => gradeRank[b.grade] - gradeRank[a.grade]
                  : sort === "rarity" ? (a, b) => rate(a) - rate(b)
                  : sort === "recentlyEarned" ? (a, b) => (b.earnedAt || 0) - (a.earnedAt || 0)
                  : sort === "name" ? (a, b) => a.name.localeCompare(b.name)
                  : null;
    return arranged(kept, compare, reversed);
}

// The game's parts, the base game first, or none when there is only the base game
function groups(list) {
    const found = [];
    for (const trophy of list) {
        if (trophy.group && !found.some(group => group.id === trophy.group))
            found.push({ id: trophy.group, name: trophy.groupName || trophy.group });
    }
    return found.length > 1 ? found : [];
}
