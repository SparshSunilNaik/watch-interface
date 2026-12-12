export const REPO = "https://github.com/SparshSunilNaik/watch-interface";
export const DOCS = `${REPO}/tree/main/docs`;
export const asset = (path: string) => `${import.meta.env.BASE_URL}${path.replace(/^\//, "")}`;
export const doc = (file: string) => `${REPO}/blob/main/docs/${file}`;
export const tree = (path: string) => `${REPO}/tree/main/${path}`;
