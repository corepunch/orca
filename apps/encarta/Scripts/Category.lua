-- One identity for a subject's UI controls, CSS classes and offline icon.
-- Display titles keep their punctuation; resource names never depend on it.
local Category = {}
function Category.slug(title)
    return (title:lower():gsub("[^a-z0-9]+", "-"):gsub("^%-+", ""):gsub("%-+$", ""))
end
return Category
