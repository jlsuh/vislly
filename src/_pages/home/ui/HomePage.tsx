import type { JSX } from 'react';
import GallerySection from './GallerySection.tsx';
import styles from './home-page.module.css';

function HomePage(): JSX.Element {
  return (
    <div className={styles.home}>
      <GallerySection />
    </div>
  );
}

export default HomePage;
